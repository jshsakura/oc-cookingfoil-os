/*
 * The USB side of file transfer: the port is taken from the serial line and given to
 * TinyUSB, which is told what kind of device this is.
 *
 * The chip's serial-and-debug unit and its USB device unit share the two USB pins, and
 * only one of them is connected at a time. Taking the pins for the device unit is what
 * ends the serial line; foil_mtp_stop(), or a restart, gives them back.
 */
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_private/usb_phy.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "hal/usb_serial_jtag_ll.h"
#include "mtp.h"
#include "sdkconfig.h"
#include "tusb.h"

/* Espressif's vendor number, as the chip itself uses. The product number is one they
 * leave to boards and is nobody's by right; a device made in numbers needs its own. */
#define USB_VID 0x303A
#define USB_PID 0x4022

/* The file calls of an MTP operation run on this task, and FAT with long names is not
 * shallow. As in net.c: with code in PSRAM a stack may live there too. */
#define STACK_SIZE 8192
#if CONFIG_SPIRAM_XIP_FROM_PSRAM
#define STACK_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#else
#define STACK_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#endif

static usb_phy_handle_t phy;
static TaskHandle_t task;
static atomic_bool running, leaving;

/* Both lines down for a while, as if the cable had been pulled: without that a computer goes on talking to the device that
 * was here before, and hears nothing. */
static void cable_out(void)
{
    const usb_serial_jtag_pull_override_vals_t none = {.dp_pu = false, .dm_pu = false, .dp_pd = true, .dm_pd = true};
    usb_serial_jtag_ll_phy_enable_pad(true);
    usb_serial_jtag_ll_phy_enable_pull_override(&none);
    vTaskDelay(pdMS_TO_TICKS(150));
}

/* The pins go back to the serial-and-debug unit, as they are when the chip starts. */
static void pins_back(void)
{
    if (phy) usb_del_phy(phy);
    phy = NULL;
    usb_serial_jtag_ll_phy_enable_external(false);
    cable_out();
    usb_serial_jtag_ll_phy_disable_pull_override();
    usb_serial_jtag_ll_phy_enable_pad(true);
}

/* The choice of unit outlives a restart, and whatever starts next expects the serial line. */
static void before_restart(void)
{
    if (atomic_load(&running)) pins_back();
}

/* Stays for good once made, and waits between one cable and the next. Only it takes TinyUSB
 * down, so nothing of it is ever taken from under a call. */
static void usb_task(void *unused)
{
    (void) unused;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (!atomic_load(&leaving)) tud_task_ext(100, false);
        tusb_deinit(0);
        mtp_store_reset();
        pins_back();
        atomic_store(&leaving, false);
        atomic_store(&running, false);
    }
}

bool foil_mtp_active(void) { return atomic_load(&running); }

void foil_mtp_stop(void)
{
    if (atomic_load(&running)) atomic_store(&leaving, true);
}

bool foil_mtp_start(void)
{
    if (atomic_load(&running)) return true;
    /* First the table, then the port: a computer asks the moment the port answers. */
    if (!mtp_store_open()) return false;
    if (!task) {
        if (xTaskCreatePinnedToCoreWithCaps(usb_task, "usb", STACK_SIZE, NULL, 5, &task, 0, STACK_CAPS) != pdPASS) {
            task = NULL;
            return false;
        }
        esp_register_shutdown_handler(before_restart);
    }
    const usb_phy_config_t config = {
        .controller = USB_PHY_CTRL_OTG,
        .target = USB_PHY_TARGET_INT,
        .otg_mode = USB_OTG_MODE_DEVICE,
        .otg_speed = USB_PHY_SPEED_UNDEFINED, /* full speed, all this chip has */
    };
    const tusb_rhport_init_t port = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
    cable_out();
    usb_serial_jtag_ll_phy_disable_pull_override();
    if (usb_new_phy(&config, &phy) != ESP_OK) phy = NULL;
    if (!phy || !tusb_init(0, &port)) {
        pins_back();
        return false;
    }
    atomic_store(&running, true);
    xTaskNotifyGive(task);
    return true;
}

/* A new connection begins with nothing half done from the last one. */
void tud_mount_cb(void) { mtp_store_reset(); }
void tud_umount_cb(void) { mtp_store_reset(); }

/* ---- what the device says it is ---- */

enum { TEXT_LANGUAGE, TEXT_MAKER, TEXT_PRODUCT, TEXT_SERIAL, TEXT_MTP };
/* Windows asks for string 0xEE once, to learn where to ask what driver a device wants. */
#define TEXT_MICROSOFT 0xEE
#define MICROSOFT_REQUEST 0x20
/* A tool on the computer asks for the serial line, which flashing and measuring need, without a hand on the cable:
 * tools/serial_back.py. */
#define SERIAL_REQUEST 0x21

#define EP_EVENT 0x81
#define EP_OUT 0x02
#define EP_IN 0x82
#define EP_SIZE 64

uint8_t const *tud_descriptor_device_cb(void)
{
    static const tusb_desc_device_t device = {
        .bLength = sizeof(tusb_desc_device_t),
        .bDescriptorType = TUSB_DESC_DEVICE,
        .bcdUSB = 0x0200,
        .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
        .idVendor = USB_VID,
        .idProduct = USB_PID,
        .bcdDevice = 0x0100,
        .iManufacturer = TEXT_MAKER,
        .iProduct = TEXT_PRODUCT,
        .iSerialNumber = TEXT_SERIAL,
        .bNumConfigurations = 1,
    };
    return (uint8_t const *) &device;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    /* One interface: the event endpoint and the pair the data moves on. The battery and
     * its charger feed the device; 100 mA is all that is asked of the port itself. */
    static const uint8_t configuration[] = {
        TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_MTP_DESC_LEN, 0, 100),
        TUD_MTP_DESCRIPTOR(0, TEXT_MTP, EP_EVENT, EP_SIZE, 16, EP_OUT, EP_IN, EP_SIZE),
    };
    (void) index;
    return configuration;
}

/* The chip's own address: the same at every start and different on every device, which
 * is what a computer tells two of them apart by. */
const char *mtp_serial(void)
{
    static char serial[13];
    if (!serial[0]) {
        uint8_t mac[6] = {0};
        esp_read_mac(mac, ESP_MAC_EFUSE_FACTORY);
        snprintf(serial, sizeof serial, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }
    return serial;
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t language)
{
    /* The interface is named "MTP": that is what Linux recognises an unlisted device by. */
    static const char *const texts[] = {[TEXT_MAKER] = "CookingFoil", [TEXT_PRODUCT] = "CookingFoil OS", [TEXT_MTP] = "MTP"};
    static uint16_t out[32];
    const char *text = NULL;
    size_t count = 0;
    (void) language;
    if (index == TEXT_LANGUAGE) {
        out[1] = 0x0409; /* English */
        count = 1;
    } else if (index == TEXT_MICROSOFT) {
        /* "MSFT100", then the request number to ask the rest with. */
        text = "MSFT100\x20";
    } else if (index == TEXT_SERIAL) {
        text = mtp_serial();
    } else if (index < TU_ARRAY_SIZE(texts)) {
        text = texts[index];
    }
    if (text) {
        for (count = 0; text[count] && count < TU_ARRAY_SIZE(out) - 1; count++) out[1 + count] = (uint8_t) text[count];
    }
    if (!count) return NULL;
    out[0] = (uint16_t) ((TUSB_DESC_STRING << 8) | (2 * count + 2));
    return out;
}

/* The answer to Windows: interface 0 wants the MTP driver. Without it Windows takes the
 * device for a camera and shows only pictures. */
bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *request)
{
    static const uint8_t wants[40] = {
        40, 0, 0, 0,                      /* length */
        0x00, 0x01,                       /* version 1.0 */
        0x04, 0x00,                       /* this is the list of drivers wanted */
        1,                                /* one entry */
        0, 0, 0, 0, 0, 0, 0,
        0, 1,                             /* interface 0 */
        'M', 'T', 'P', 0, 0, 0, 0, 0,     /* the driver */
    };
    if (stage != CONTROL_STAGE_SETUP) return true;
    if (request->bRequest == SERIAL_REQUEST && request->bmRequestType_bit.direction == TUSB_DIR_OUT) {
        foil_mtp_stop();
        return tud_control_status(rhport, request);
    }
    if (request->bRequest != MICROSOFT_REQUEST || request->wIndex != 0x0004) return false;
    /* The buffer is only read, though the call does not say so. */
    return tud_control_xfer(rhport, request, (void *) (uintptr_t) wants, sizeof wants);
}
