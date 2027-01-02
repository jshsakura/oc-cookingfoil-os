/* USB-A gamepad host. Only this client task owns the device and transfers. */
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "usb/usb_host.h"
#include "usb_pad.h"
#include "usb_decode.h"
#include "pad_profiles.h"
#include "nvs.h"

static usb_host_client_handle_t client;
static usb_device_handle_t dev;
static usb_transfer_t *rx, *desc;
static foil_pad_t hid;
static int addr, iface=-1;
static void identify(void)
{
    const usb_device_desc_t *d;
    usb_device_info_t info = {0};
    if (usb_host_get_device_descriptor(dev, &d) != ESP_OK) return;
    const uint16_t key[] = {d->idVendor, d->idProduct, d->bcdDevice, iface};
    const usb_str_desc_t *serial = usb_host_device_info(dev, &info) == ESP_OK ? info.str_desc_serial_num : NULL;
    const int length = serial && serial->bLength > 2 ? serial->bLength : 0;
    char name[40];
    snprintf(name, sizeof name, "USB %04X:%04X", d->idVendor, d->idProduct);
    profiles_connect(PP_USB, key, sizeof key, serial, length, name, !length);
}
static int report_len;
static bool gone, busy, numbered;
static unsigned stick;
static atomic_uint state, kind, changes;
static uint32_t mapping[15]; /* UI thread only, zero keeps the original key. */

static bool profile(unsigned slot, bool save) {
    if (slot>3) return false;
    nvs_handle_t h;
    char key[]="y04_0";
    key[4]+=(char)slot;
    if (nvs_open("usbpad",save ? NVS_READWRITE : NVS_READONLY,&h)!=ESP_OK) return false;
    uint32_t data[15];
    size_t size=sizeof data;
    bool ok;
    if(save) ok=nvs_set_blob(h,key,mapping,sizeof mapping)==ESP_OK && nvs_commit(h)==ESP_OK;
    else {
        ok=nvs_get_blob(h,key,data,&size)==ESP_OK && size==sizeof data;
        for(int i=0;ok && i<15;i++) ok=data[i]<32768 && !(data[i] & (data[i]-1));
        if(ok) memcpy(mapping,data,size);
    }
    nvs_close(h);
    return ok;
}

uint32_t usb_pad_held(void) {
    unsigned raw=atomic_load(&state), mapped=0;
    if (atomic_load(&kind)!=1) return raw;
    for (unsigned i=0;i<15;i++)
        if (raw & (1u<<i)) mapped |= mapping[i] ? mapping[i] : (1u<<i);
    return mapped;
}

void usb_pad_status(uint32_t ble) {
    unsigned u=profiles_apply(PP_USB, usb_pad_held());
    ble=profiles_apply(PP_BLE, ble);
    printf("USBPAD kind=%u raw=%04x usb=%04x ble=%04x game=%04x changes=%u\n",
        atomic_load(&kind),atomic_load(&state),u,(unsigned)ble,(unsigned)foil_pad_game(ble|u),atomic_load(&changes));
}

bool usb_pad_command(const char *line) {
    if (!strcmp(line,"usbmap reset")) {
        memset(mapping,0,sizeof mapping);
        puts("USBMAP reset");
        return true;
    }
    if (strncmp(line,"usbmap ",7)) return false;
    unsigned from,to;
    if(sscanf(line+7,"save %u",&from)==1 || sscanf(line+7,"load %u",&from)==1) {
        printf("USBMAP profile %s\n",profile(from,line[7]=='s')?"ok":"failed");
        return true;
    }
    if (sscanf(line+7,"%u %u",&from,&to)==2 && from<15 && to<15) {
        mapping[from]=1u<<to;
        printf("USBMAP %u %u\n",from,to);
    } else puts("USBMAP expected two indices 0..14");
    return true;
}

static void daemon_task(void *arg) {
    for (;;) {
        uint32_t flags;
        if (usb_host_lib_handle_events(portMAX_DELAY,&flags)!=ESP_OK) vTaskDelay(10);
    }
}

static void event(const usb_host_client_event_msg_t *e,void *arg) {
    if(e->event==USB_HOST_CLIENT_EVENT_NEW_DEV) addr=e->new_dev.address;
    if(e->event==USB_HOST_CLIENT_EVENT_DEV_GONE && dev==e->dev_gone.dev_hdl) {
        gone=true;
        atomic_store(&state,0);
    }
}

static void received(usb_transfer_t *x) {
    busy=false;
    if(x->status!=USB_TRANSFER_STATUS_COMPLETED || gone) { gone=true; return; }
    int n=x->actual_num_bytes;
    uint8_t *p=x->data_buffer;
    if (x==desc) {
        if (n!=8+report_len || n<=8 || !usb_game_descriptor(p+8,n-8) ||
            !foil_pad_learn(&hid,0,p+8,n-8)) { gone=true; return; }
        for(int i=0;i<hid.count;i++) if(hid.field[i].id) numbered=true;
        atomic_store(&kind,2);
        identify();
        puts("USBPAD HID ready");
        return;
    }
    if(n<=0 || n>x->num_bytes) return;
    unsigned was=atomic_load(&state);
    hid.deadzone=profiles_deadzone(PP_USB);
    unsigned next=atomic_load(&kind)==1 ? usb_y04(p,n,&stick,was,hid.deadzone) :
        foil_pad_hear(&hid,0,numbered?p[0]:0,p+numbered,n-numbered);
    profiles_input(PP_USB, atomic_load(&kind)==1 ? next : foil_pad_sources(&hid));
    if(next!=was) {
        atomic_store(&state,next);
        atomic_fetch_add(&changes,1);
    }
}

static bool attach(int a) {
    const usb_device_desc_t *d;
    const usb_config_desc_t *cfg;
    if(usb_host_device_open(client,a,&dev)!=ESP_OK) return false;
    if(usb_host_get_device_descriptor(dev,&d)!=ESP_OK ||
       usb_host_get_active_config_descriptor(dev,&cfg)!=ESP_OK) return false;
    const uint8_t *p=(const uint8_t *)cfg;
    int candidate=-1, ep=0, size=0, report=0;
    bool xusb=false;
    for(int left=cfg->wTotalLength;left>=2 && p[0]>=2 && p[0]<=left;left-=p[0],p+=p[0]) {
        if(p[1]==4 && p[0]>=9) {
            report=0;
            xusb=d->idVendor==0x045e && d->idProduct==0x028e && p[5]==255 && p[6]==93 && p[7]==1;
            candidate=(p[3]==0 && (xusb || (p[5]==3 && p[6]==0 && p[7]==0)))?p[2]:-1;
        }
        if(p[1]==0x21 && p[0]>=9 && p[6]==0x22) report=usb_word(p+7);
        if(p[1]==5 && p[0]>=7 && candidate>=0 && (p[2]&128) && (p[3]&3)==3) {
            size=usb_word(p+4);
            if(size<1 || size>1024 || (xusb ? size<20 : report<1 || report>2048)) continue;
            ep=p[2];
            break;
        }
    }
    if(!ep || usb_host_interface_claim(client,dev,candidate,0)!=ESP_OK) return false;
    iface=candidate;
    if(usb_host_transfer_alloc(size,0,&rx)!=ESP_OK) return false;
    rx->device_handle=dev;
    rx->bEndpointAddress=ep;
    rx->num_bytes=size;
    rx->callback=received;
    printf("USBPAD %04x:%04x iface=%d ep=%02x\n",d->idVendor,d->idProduct,iface,ep);
    if(xusb) { atomic_store(&kind,1); identify(); return true; }
    if(usb_host_transfer_alloc(8+((report+63)&~63),0,&desc)!=ESP_OK) return false;
    uint8_t setup[8]={0x81,6,0,0x22,iface,0,report&255,report>>8};
    memcpy(desc->data_buffer,setup,8);
    desc->device_handle=dev;
    desc->bEndpointAddress=0;
    report_len=report;
    if(!d->bMaxPacketSize0 || d->bMaxPacketSize0>64) return false;
    desc->num_bytes=8+usb_round_up_to_mps(report,d->bMaxPacketSize0);
    desc->callback=received;
    busy=usb_host_transfer_submit_control(client,desc)==ESP_OK;
    return busy;
}

static void task(void *arg) {
    for(;;) {
        usb_host_client_handle_events(client,pdMS_TO_TICKS(50));
        if(gone && !busy) {
            profiles_disconnect(PP_USB);
            atomic_store(&state,0);
            atomic_store(&kind,0);
            if(rx) usb_host_transfer_free(rx);
            if(desc) usb_host_transfer_free(desc);
            if(iface>=0) usb_host_interface_release(client,dev,iface);
            if(dev) usb_host_device_close(client,dev);
            rx=desc=NULL;iface=-1;dev=NULL;gone=false;stick=0;numbered=false;
            foil_pad_forget(&hid);
            puts("USBPAD closed");
        }
        if(addr && !dev) {gone=!attach(addr);addr=0;}
        if(rx && !busy && !gone) {
            /* Do not service identical 8 kHz reports in a tight loop. */
            vTaskDelay(1);
            busy=usb_host_transfer_submit(rx)==ESP_OK;
            if(!busy) gone=true;
        }
    }
}

/* Whatever is missing, everything taken so far is given back: a tablet without the port still starts. */
void usb_pad_start(void) {
    const uint32_t far = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    const usb_host_config_t hc={.intr_flags=ESP_INTR_FLAG_LEVEL1};
    if(usb_host_install(&hc)!=ESP_OK) {puts("USBPAD host unavailable");return;}
    const usb_host_client_config_t cc={.max_num_event_msg=8,.async={.client_event_callback=event}};
    TaskHandle_t daemon=NULL;
    bool good=usb_host_client_register(&cc,&client)==ESP_OK;
    if(good) {
        good=xTaskCreatePinnedToCoreWithCaps(daemon_task,"usbhost",3584,NULL,5,&daemon,0,far)==pdPASS &&
             xTaskCreatePinnedToCoreWithCaps(task,"usbpad",5120,NULL,4,NULL,0,far)==pdPASS;
        if(good) return;
        if(daemon) vTaskDeleteWithCaps(daemon);
        usb_host_client_deregister(client);
    }
    /* The library lets go only after it was told that its last client left. */
    uint32_t flags;
    usb_host_lib_handle_events(0,&flags);
    usb_host_uninstall();
    puts("USBPAD no memory");
}
