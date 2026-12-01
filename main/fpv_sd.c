/* SPDX-License-Identifier: GPL-3.0-only
 * Snapshot recorder. Filesystem work belongs to one worker, never capture.
 * Shared SPI ownership covers each bounded application I/O, not USB output.
 * Card busy times remain hardware-dependent and are measured, not assumed. */
#include "fpv_sd.h"
#include "fpv_lcd.h"
#include "fpv_board.h"
#include "fpv_pgm.h"
#include "driver/sdspi_host.h"
#include "esp_vfs_fat.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_rom_crc.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <strings.h>
#include <inttypes.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define SLOTS 4
#define CHUNK 4096
#define ROOT "/sdcard"
#define DIRECTORY ROOT "/FPVLOG"
static SemaphoreHandle_t bus;
static QueueHandle_t available,ready;
static fpv_snapshot_t *images;
static uint8_t *bounce;
static char *header;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static struct {
    bool mounted,usable,busy,verify_pending,verified;
    unsigned mode,pending,outstanding,saved,dropped,skipped,errors,highwater,seconds;
    unsigned max_io_us,last_us,last_header,last_size;
    int error;
    uint32_t crc;
    uint64_t bytes,free_bytes;
    char last[48];
} state;
static int64_t next_at;
static unsigned file_number;

static void take_bus(void) {xSemaphoreTake(bus,portMAX_DELAY);}
static void release_bus(int64_t start) {
    unsigned elapsed=(unsigned)(esp_timer_get_time()-start);
    portENTER_CRITICAL(&lock);
    if(elapsed>state.max_io_us)state.max_io_us=elapsed;
    portEXIT_CRITICAL(&lock);
    xSemaphoreGive(bus);
}
static void fail(int error) {
    portENTER_CRITICAL(&lock);
    state.errors++;state.error=error?error:EIO;state.mode=0;state.pending=0;
    portEXIT_CRITICAL(&lock);
    fpv_lcd_refresh(15);
    fpv_lcd_notice("SD WRITE ERROR");
}
static bool write_chunks(int fd,const void *data,size_t bytes) {
    const uint8_t *p=data;
    while(bytes) {
        unsigned n=bytes>CHUNK?CHUNK:(unsigned)bytes;
        memcpy(bounce,p,n);
        take_bus();int64_t start=esp_timer_get_time();
        ssize_t wrote=write(fd,bounce,n);
        int error=errno;release_bus(start);
        if(wrote<=0) {errno=error?error:EIO;return false;}
        p+=wrote;bytes-=(size_t)wrote;
        vTaskDelay(1); /* capture and LCD retain scheduling opportunities */
    }
    return true;
}
static bool save_image(fpv_snapshot_t *image) {
    uint64_t free_bytes;
    portENTER_CRITICAL(&lock);free_bytes=state.free_bytes;portEXIT_CRITICAL(&lock);
    if(free_bytes<2*1024*1024) {errno=ENOSPC;return false;}
    unsigned bytes=FPV_WIDTH*image->height;
    uint32_t crc=esp_rom_crc32_le(0,image->pixels,bytes);
    size_t h=fpv_pgm_header(header,4096,image->height,image->mhz,image->norm,
                          image->synthetic,image->timestamp,crc,image->ages,image->flags);
    if(!h) {errno=EOVERFLOW;return false;}
    char path[48];int fd=-1;
    take_bus();int64_t start=esp_timer_get_time();
    int mk=mkdir(DIRECTORY,0755);
    if(mk<0&&errno!=EEXIST) {int e=errno;release_bus(start);errno=e;return false;}
    int error=errno;release_bus(start);
    /* O_EXCL maps to FatFs FA_CREATE_NEW. Never hold the shared bus across
     * a run of filename collisions, even after an interrupted previous boot. */
    for(unsigned attempt=0;attempt<10000&&file_number<10000000;attempt++) {
        snprintf(path,sizeof(path),DIRECTORY "/F%07u.PGM",file_number++);
        take_bus();start=esp_timer_get_time();
        fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0644);
        error=errno;release_bus(start);
        if(fd>=0||error!=EEXIST)break;
        vTaskDelay(1);
    }
    if(fd<0) {errno=error;return false;}
    bool ok=write_chunks(fd,header,h)&&write_chunks(fd,image->pixels,bytes);
    error=errno;
    take_bus();start=esp_timer_get_time();
    if(ok&&fsync(fd)<0) {ok=false;error=errno;}
    if(close(fd)<0) {ok=false;error=errno;}
    uint64_t total=0,remaining=free_bytes;
    if(ok&&esp_vfs_fat_info(ROOT,&total,&remaining)!=ESP_OK) {ok=false;error=EIO;}
    release_bus(start);
    if(!ok) {errno=error;return false;} /* retain partial file; never delete user data */
    portENTER_CRITICAL(&lock);
    state.saved++;state.bytes+=h+bytes;state.free_bytes=remaining;
    state.crc=crc;state.last_header=h;state.last_size=h+bytes;state.verified=false;
    memcpy(state.last,path,sizeof(path));
    unsigned saved=state.saved;
    portEXIT_CRITICAL(&lock);
    char notice[27];snprintf(notice,sizeof(notice),"SAVED %u",saved);fpv_lcd_notice(notice);
    return true;
}
static bool verify_last(void) {
    char path[48];unsigned h,size;uint32_t expected;
    portENTER_CRITICAL(&lock);
    memcpy(path,state.last,sizeof(path));h=state.last_header;size=state.last_size;expected=state.crc;
    portEXIT_CRITICAL(&lock);
    if(!path[0]) {errno=ENOENT;return false;}
    take_bus();int64_t start=esp_timer_get_time();
    int fd=open(path,O_RDONLY);struct stat st;
    bool ok=fd>=0&&fstat(fd,&st)==0&&(unsigned)st.st_size==size&&lseek(fd,h,SEEK_SET)==(off_t)h;
    release_bus(start);
    uint32_t crc=0;unsigned left=size-h;
    while(ok&&left) {
        unsigned n=left>CHUNK?CHUNK:left;
        take_bus();start=esp_timer_get_time();ssize_t got=read(fd,bounce,n);release_bus(start);
        if(got<=0) {ok=false;break;}
        crc=esp_rom_crc32_le(crc,bounce,got);left-=(unsigned)got;vTaskDelay(1);
    }
    if(fd>=0) {take_bus();start=esp_timer_get_time();close(fd);release_bus(start);}
    return ok&&!left&&crc==expected;
}
static void writer(void *arg) {
    (void)arg;
    for(;;) {
        unsigned index;
        if(xQueueReceive(ready,&index,pdMS_TO_TICKS(100))==pdTRUE) {
            int64_t start=esp_timer_get_time();
            portENTER_CRITICAL(&lock);state.busy=true;bool proceed=state.error==0;portEXIT_CRITICAL(&lock);
            if(proceed&&!save_image(&images[index]))fail(errno);
            portENTER_CRITICAL(&lock);
            state.last_us=(unsigned)(esp_timer_get_time()-start);state.busy=false;state.outstanding--;
            portEXIT_CRITICAL(&lock);
            xQueueSend(available,&index,0);
        }
        portENTER_CRITICAL(&lock);
        bool verify=state.verify_pending;
        if(verify) {state.verify_pending=false;state.busy=true;}
        portEXIT_CRITICAL(&lock);
        if(verify) {
            bool ok=verify_last();
            portENTER_CRITICAL(&lock);state.verified=ok;state.busy=false;portEXIT_CRITICAL(&lock);
            if(!ok)fail(EIO);
        }
    }
}
static void release_buffers(void) {
    if(images)for(unsigned i=0;i<SLOTS;i++)free(images[i].pixels);
    free(images);images=NULL;free(bounce);bounce=NULL;free(header);header=NULL;
    if(available)vQueueDelete(available);
    if(ready)vQueueDelete(ready);
    available=ready=NULL;
}
void fpv_sd_init(SemaphoreHandle_t shared_spi) {
    bus=shared_spi;
    state.seconds=10;
    sdmmc_host_t host=SDSPI_HOST_DEFAULT();host.slot=SPI2_HOST;host.max_freq_khz=10000;
    sdspi_device_config_t device=SDSPI_DEVICE_CONFIG_DEFAULT();
    device.host_id=SPI2_HOST;device.gpio_cs=FPV_PIN_SD_CS;
    esp_vfs_fat_sdmmc_mount_config_t mount={.format_if_mount_failed=false,.max_files=2};
    sdmmc_card_t *card=NULL;
    esp_err_t error=esp_vfs_fat_sdspi_mount(ROOT,&host,&device,&mount,&card);
    state.error=error;
    if(error!=ESP_OK)return;
    state.mounted=true;
    uint64_t total=0,free_bytes=0;
    error=esp_vfs_fat_info(ROOT,&total,&free_bytes);
    if(error!=ESP_OK) {state.error=error;return;}
    state.free_bytes=free_bytes;
    // Read directory metadata before LCD/RF capture starts, avoiding repeated
    // first-save collision probes. No existing file is opened or modified.
    DIR *dir=opendir(DIRECTORY);
    if(dir) {
        struct dirent *entry;
        while((entry=readdir(dir))) {
            const char *name=entry->d_name;
            if(strlen(name)!=12||(name[0]!='F'&&name[0]!='f')||strcasecmp(name+8,".PGM"))continue;
            unsigned number=0,j;
            for(j=1;j<8;j++) {
                if(name[j]<'0'||name[j]>'9')break;
                number=number*10+(unsigned)(name[j]-'0');
            }
            if(j==8&&number>=file_number)file_number=number+1;
        }
        closedir(dir);
    }
    images=heap_caps_calloc(SLOTS,sizeof(*images),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    bounce=heap_caps_malloc(CHUNK,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
    header=heap_caps_malloc(4096,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    available=xQueueCreate(SLOTS,sizeof(unsigned));ready=xQueueCreate(SLOTS,sizeof(unsigned));
    bool ok=images&&bounce&&header&&available&&ready;
    if(images)for(unsigned i=0;i<SLOTS;i++) {
        images[i].pixels=heap_caps_malloc(FPV_WIDTH*FPV_ROWS,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        ok=ok&&images[i].pixels;
    }
    if(!ok) {state.error=ENOMEM;release_buffers();return;}
    for(unsigned i=0;i<SLOTS;i++)xQueueSend(available,&i,0);
    if(xTaskCreate(writer,"fpv_sd",4096,NULL,1,NULL)!=pdPASS) {state.error=ENOMEM;release_buffers();return;}
    state.usable=true;state.error=0;
}
int fpv_sd_mode(void) {portENTER_CRITICAL(&lock);unsigned mode=state.mode;portEXIT_CRITICAL(&lock);return mode;}
void fpv_sd_ui(fpv_sd_ui_t *out) {
    portENTER_CRITICAL(&lock);
    *out=(fpv_sd_ui_t){.ready=state.usable,.mode=state.mode,.seconds=state.seconds,
        .saved=state.saved,.dropped=state.dropped,.outstanding=state.outstanding,.error=state.error};
    portEXIT_CRITICAL(&lock);
}
bool fpv_sd_idle(void) {
    portENTER_CRITICAL(&lock);
    bool idle=!state.mode&&!state.pending&&!state.outstanding&&!state.busy&&!state.verify_pending;
    portEXIT_CRITICAL(&lock);return idle;
}
void fpv_sd_service(void) {
    if(!state.usable)return;
    static unsigned previous_mode,previous_seconds;
    int64_t now=esp_timer_get_time();unsigned mode,seconds;
    portENTER_CRITICAL(&lock);
    mode=state.mode;seconds=state.seconds;
    if(mode!=previous_mode||seconds!=previous_seconds) {next_at=now;previous_mode=mode;previous_seconds=seconds;}
    bool manual=state.pending!=0;
    bool periodic=mode&&now>=next_at;
    bool due=periodic||manual;
    if(due&&state.pending)state.pending--;
    portEXIT_CRITICAL(&lock);
    if(!due)return;
    int64_t interval=mode==2?500000:(int64_t)seconds*1000000;
    // Keep a periodic deadline rather than rounding each due time to the
    // current LCD frame (which can halve the requested recording rate).
    if(periodic) {if(next_at<now-interval)next_at=now;next_at+=interval;}
    unsigned index;
    if(xQueueReceive(available,&index,0)!=pdTRUE) {
        portENTER_CRITICAL(&lock);state.dropped++;portEXIT_CRITICAL(&lock);
        if(manual)fpv_lcd_notice("SD QUEUE FULL");
        return;
    }
    portENTER_CRITICAL(&lock);state.outstanding++;
    if(state.outstanding>state.highwater)state.highwater=state.outstanding;
    portEXIT_CRITICAL(&lock);
    if(fpv_lcd_snapshot(&images[index]))xQueueSend(ready,&index,0);
    else {
        portENTER_CRITICAL(&lock);state.outstanding--;state.skipped++;portEXIT_CRITICAL(&lock);
        xQueueSend(available,&index,0);
        if(manual)fpv_lcd_notice("NO VIDEO TO SAVE");
    }
}
bool fpv_sd_command(const char *line,char *reply,size_t size) {
    if(!strcmp(line,"SDSTATUS")) {
        portENTER_CRITICAL(&lock);typeof(state) s=state;portEXIT_CRITICAL(&lock);
        snprintf(reply,size,"SD mounted=%u ready=%u mode=%u every_s=%u queued=%u busy=%u saved=%u drop=%u skipped=%u errors=%u err=%d highwater=%u io_max_us=%u last_us=%u bytes=%" PRIu64 " free_kb=%" PRIu64 " verified=%u crc=%08" PRIx32 " file=%s\n",
            s.mounted,s.usable,s.mode,s.seconds,s.outstanding,s.busy,s.saved,s.dropped,s.skipped,s.errors,s.error,s.highwater,s.max_io_us,s.last_us,s.bytes,s.free_bytes/1024,s.verified,s.crc,s.last[0]?s.last:"-");
        return true;
    }
    unsigned seconds=0;char extra;
    bool every=!strncmp(line,"REC EVERY ",10)&&sscanf(line,"REC EVERY %u %c",&seconds,&extra)==1&&seconds>=10&&seconds<=3600;
    if(!strncmp(line,"REC EVERY",9)&&!every) {snprintf(reply,size,"SD ERROR interval must be 10..3600 seconds\n");return true;}
    bool stop=!strcmp(line,"REC OFF"),live=!strcmp(line,"REC LIVE")||every,log=!strcmp(line,"REC LOG"),snap=!strcmp(line,"SNAP"),verify=!strcmp(line,"SDVERIFY");
    if(!stop&&!live&&!log&&!snap&&!verify)return false;
    if(stop) {
        portENTER_CRITICAL(&lock);state.mode=0;state.pending=0;portEXIT_CRITICAL(&lock);
        fpv_lcd_refresh(15);snprintf(reply,size,"SD REC OFF (queued images drain)\n");return true;
    }
    portENTER_CRITICAL(&lock);
    bool usable=state.usable&&!state.error;
    bool idle=!state.mode&&!state.outstanding&&!state.busy&&!state.verify_pending;
    bool has_last=state.last[0]!=0,full=state.pending>=SLOTS;
    if(usable) {
        if(verify&&idle&&has_last)state.verify_pending=true;
        else if(snap&&state.pending<SLOTS)state.pending++;
        else if(live||log) {state.mode=log?2:1;if(every)state.seconds=seconds;}
    }
    portEXIT_CRITICAL(&lock);
    if(!usable)snprintf(reply,size,"SD ERROR unavailable; SDSTATUS for details\n");
    else if(verify&&!idle)snprintf(reply,size,"SD ERROR REC OFF and wait for idle before verifying\n");
    else if(verify&&!has_last)snprintf(reply,size,"SD ERROR no completed snapshot\n");
    else if(snap&&full)snprintf(reply,size,"SD ERROR snapshot requests full\n");
    else {
        if(live||log)fpv_lcd_refresh(log?5:15);
        snprintf(reply,size,"SD %s queued\n",line);
    }
    return true;
}
void fpv_sd_export(bool (*send)(const void *,size_t)) {
    char path[48],msg[100];unsigned size;
    if(!fpv_sd_idle()||!state.usable) {const char *e="SD ERROR recorder must be idle\n";send(e,strlen(e));return;}
    portENTER_CRITICAL(&lock);memcpy(path,state.last,sizeof(path));size=state.last_size;portEXIT_CRITICAL(&lock);
    if(!path[0]||size>45000) {const char *e="SD ERROR no completed snapshot\n";send(e,strlen(e));return;}
    take_bus();int64_t start=esp_timer_get_time();int fd=open(path,O_RDONLY);release_bus(start);
    if(fd<0) {const char *e="SD ERROR open\n";send(e,strlen(e));return;}
    int n=snprintf(msg,sizeof(msg),"SDDATA %u %s\n",size,path);
    bool ok=send(msg,n);unsigned left=size;
    while(ok&&left) {
        unsigned count=left>CHUNK?CHUNK:left;
        take_bus();start=esp_timer_get_time();ssize_t got=read(fd,bounce,count);release_bus(start);
        if(got<=0) {ok=false;break;}
        ok=send(bounce,got);left-=(unsigned)got;
    }
    take_bus();start=esp_timer_get_time();close(fd);release_bus(start);
    const char *end=ok?"\nSDEND\n":"\nSD ERROR export\n";send(end,strlen(end));
}
