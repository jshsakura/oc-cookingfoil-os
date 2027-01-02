"""Run the configured FatFs driver on a synthetic block device in RAM only.
Usage: python gallery_storage.py BUILD/components/fatfs/src ZIG"""
import sys,tempfile,subprocess,re
from pathlib import Path
driver=Path(sys.argv[1]).resolve()
cc=Path(sys.argv[2]).resolve()
assert re.search(r'^#define FF_FS_EXFAT\s+1', (driver/'ffconf.h').read_text(), re.M)
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    for name in ['freertos/FreeRTOS.h','freertos/semphr.h','sys/param.h']:
        path=root/name
        path.parent.mkdir(exist_ok=True)
        path.write_text('')
    (root/'sdkconfig.h').write_text('''
#pragma once
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define CONFIG_FATFS_CODEPAGE 437
#define CONFIG_FATFS_LFN_HEAP 1
#define CONFIG_FATFS_MAX_LFN 255
#define CONFIG_FATFS_VOLUME_COUNT 2
#define CONFIG_WL_SECTOR_SIZE 4096
#define CONFIG_FATFS_PER_FILE_CACHE 1
#define CONFIG_FATFS_FS_LOCK 0
#define CONFIG_FATFS_USE_DYN_BUFFERS 1
#define CONFIG_FATFS_TIMEOUT_MS 1000
#define portTICK_PERIOD_MS 1
''')
    (root/'test.c').write_text(r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "diskio.h"
PARTITION VolToPart[2]={{0,0},{1,0}};
DWORD get_fattime(void){return 0x5e210000;}
static LBA_t sectors;
static BYTE *blocks[8192];
void *ff_memalloc(UINT n){return malloc(n);}
void ff_memfree(void *p){free(p);}
int ff_mutex_create(int i){return 1;}
void ff_mutex_delete(int i){}
int ff_mutex_take(int i){return 1;}
void ff_mutex_give(int i){}
DSTATUS disk_initialize(BYTE d){return 0;}
DSTATUS disk_status(BYTE d){return 0;}
DRESULT disk_read(BYTE d,BYTE *b,LBA_t s,UINT n){
    assert(s+n<=sectors);
    for(;n;n--,s++,b+=512){
        if(blocks[s/65536])memcpy(b,blocks[s/65536]+(s%65536)*512,512);
        else memset(b,0,512);
    }
    return RES_OK;
}
DRESULT disk_write(BYTE d,const BYTE *b,LBA_t s,UINT n){
    assert(s+n<=sectors);
    for(;n;n--,s++,b+=512){
        if(!blocks[s/65536])blocks[s/65536]=calloc(65536,512);
        memcpy(blocks[s/65536]+(s%65536)*512,b,512);
    }
    return RES_OK;
}
DRESULT disk_ioctl(BYTE d,BYTE cmd,void *b){
    switch(cmd){
    case CTRL_SYNC:break;
    case GET_SECTOR_COUNT:*(LBA_t*)b=sectors;break;
    case GET_SECTOR_SIZE:*(WORD*)b=512;break;
    case GET_BLOCK_SIZE:*(DWORD*)b=8;break;
    default:return RES_PARERR;
    }
    return RES_OK;
}
int main(void){
    for(int gb=32;gb<=256;gb*=2){
        sectors=(LBA_t)gb*2097152;
        FATFS fs={0},*ptr;
        FIL file={0};UINT n;char buf[12]={0};
        BYTE scratch[32768];MKFS_PARM opt={.fmt=(gb==32?FM_FAT32:FM_EXFAT)|FM_SFD};
        assert(f_mkfs("0:",&opt,scratch,sizeof scratch)==FR_OK);
        assert(f_mount(&fs,"0:",1)==FR_OK);
        assert(fs.fs_type==(gb==32?FS_FAT32:FS_EXFAT));
        assert(f_mkdir("0:/imageviewer")==FR_OK);
        assert(f_open(&file,"0:/imageviewer/reader.bin",FA_CREATE_NEW|FA_WRITE)==FR_OK);
        assert(f_write(&file,"test",4,&n)==FR_OK && n==4 && f_close(&file)==FR_OK);
        assert(f_mount(NULL,"0:",0)==FR_OK);
        assert(f_mount(&fs,"0:",1)==FR_OK);
        assert(f_open(&file,"0:/imageviewer/reader.bin",FA_READ)==FR_OK);
        assert(f_read(&file,buf,4,&n)==FR_OK && n==4 && !strcmp(buf,"test") && f_close(&file)==FR_OK);
        DWORD available;
        assert(f_getfree("0:",&available,&ptr)==FR_OK);
        assert(((uint64_t)available*fs.csize*512>>30)==gb-1);
        assert(f_mount(NULL,"0:",0)==FR_OK);
        for(int i=0;i<8192;i++){free(blocks[i]);blocks[i]=NULL;}
        printf("PASS FatFs synthetic %d GiB %s mount/write/remount/read/free\n",gb,gb==32?"FAT32":"exFAT");
    }
}
''')
    subprocess.run([cc,"cc","-O1","-I.",f"-I{driver}",driver/"ff.c",driver/"ffunicode.c","test.c","-o","test.exe"],cwd=tmp,check=True)
    subprocess.run([root/"test.exe"],cwd=tmp,check=True,timeout=40)
