/* SPDX-License-Identifier: GPL-3.0-only
 * Standalone Waveshare prototype using ESPsoup's existing capture and DSP.
 * The finite-dump path deliberately avoids MODEM_DIAG GPIO outputs: this
 * board has too few unclaimed pads for the stock eight-pad PARLIO routing.
 * Gaps are counted by cont_t; this is NOT sample-gapless reception.
 */
#include "fpv_lcd.h"
#include "fpv_sd.h"
#include "fpv_controls.h"
#include "fpv_level.h"
#include "esp_system.h"
#include "soc/lp_aon_reg.h"
#include "fpv_channels.h"
#include "fpv_probe.h"

/* A bounded, nonblocking USB queue. Only the capture task produces/drains it;
 * an unplugged host can drop whole new messages but cannot stall acquisition. */
static char fpv_tx[2048];
static unsigned fpv_tx_head,fpv_tx_tail,fpv_tx_drops;
static void fpv_tx_pump(void) {
    if(fpv_tx_head==fpv_tx_tail)return;
    unsigned off=fpv_tx_tail%sizeof(fpv_tx),n=fpv_tx_head-fpv_tx_tail;
    if(n>sizeof(fpv_tx)-off)n=sizeof(fpv_tx)-off;
    if(n>64)n=64;
    int sent=burst_serial_try_send(fpv_tx+off,n);
    if(sent>0)fpv_tx_tail+=(unsigned)sent;
}
static void fpv_message(const char *text) {
    unsigned n=strlen(text);
    if(n>sizeof(fpv_tx)-(fpv_tx_head-fpv_tx_tail)) {fpv_tx_drops++;return;}
    for(unsigned i=0;i<n;i++)fpv_tx[(fpv_tx_head+i)%sizeof(fpv_tx)]=text[i];
    fpv_tx_head+=n;
}
static void fpv_tx_drain(void) {
    int64_t deadline=esp_timer_get_time()+100000;
    while(fpv_tx_head!=fpv_tx_tail&&esp_timer_get_time()<deadline) {fpv_tx_pump();vTaskDelay(1);}
}
/* GRAB and SCOPE: one run of bytes over USB, for a host with no SD card to
 * read. It waits in PSRAM and leaves in FIFO-sized pieces between capture
 * blocks. It starts only once the text queue is empty and text waits until it
 * is done, so the header line and the bytes arrive unbroken. A host that stops
 * reading loses the rest after two seconds; capture never waits for it. */
enum {FPV_BLOB_HEADER=256,FPV_SCOPE_MAX=64,FPV_SCOPE_BINS=2048,FPV_BLOB_MAX=FPV_SCOPE_MAX*(4+2*FPV_SCOPE_BINS)};
static uint8_t *fpv_blob;
static unsigned fpv_blob_size,fpv_blob_sent;
static bool fpv_blob_leaving;
static int64_t fpv_blob_moved;
static bool fpv_blob_busy(void) {return fpv_blob_sent<fpv_blob_size;}
static uint8_t *fpv_blob_room(void) {
    if(!fpv_blob)fpv_blob=heap_caps_malloc(FPV_BLOB_HEADER+FPV_BLOB_MAX,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    return fpv_blob?fpv_blob+FPV_BLOB_HEADER:NULL;
}
static void fpv_blob_send(const char *header,int n,unsigned bytes) {
    memcpy(fpv_blob+FPV_BLOB_HEADER-n,header,(size_t)n);
    fpv_blob_sent=FPV_BLOB_HEADER-(unsigned)n;fpv_blob_size=FPV_BLOB_HEADER+bytes;
    fpv_blob_leaving=false;fpv_blob_moved=esp_timer_get_time();
}
static void fpv_tx_service(void) {
    if(fpv_blob_busy()&&(fpv_blob_leaving||fpv_tx_head==fpv_tx_tail)) {
        unsigned n=fpv_blob_size-fpv_blob_sent;
        int64_t now=esp_timer_get_time();
        int sent=burst_serial_try_send(fpv_blob+fpv_blob_sent,n>64?64:n);
        if(sent>0) {fpv_blob_sent+=(unsigned)sent;fpv_blob_leaving=true;fpv_blob_moved=now;}
        else if(now-fpv_blob_moved>2000000)fpv_blob_sent=fpv_blob_size;
        if(!fpv_blob_busy())fpv_blob_leaving=false;
    } else fpv_tx_pump();
}
static unsigned fpv_channel, fpv_carrier=5805, fpv_norm, fpv_gain=50;
static bool fpv_custom,fpv_scan=true,fpv_pattern;
static unsigned fpv_hot=1;

/* SCOPE: what the decoder was given. One block is its 8192 raw samples and
 * the 2048 frequency bins made from them. More blocks are bins only, each
 * led by the count of samples lost before it, so a host can lay them on one
 * time axis. A capture can wait for a carrier or for line lock. */
enum {FPV_SCOPE_NOW=1,FPV_SCOPE_RF,FPV_SCOPE_LOCK};
static unsigned fpv_scope_blocks,fpv_scope_kept,fpv_scope_trigger,fpv_scope_seen;
static void fpv_scope_command(const char *args) {
    unsigned blocks=1,trigger=FPV_SCOPE_NOW;int used=0;
    while(*args==' ')args++;
    if(sscanf(args,"%u%n",&blocks,&used)==1)args+=used;
    while(*args==' ')args++;
    if(!strcmp(args,"OFF")) {fpv_scope_blocks=0;fpv_message("SCOPE OFF\n");return;}
    if(!strcmp(args,"RF"))trigger=FPV_SCOPE_RF;
    else if(!strcmp(args,"LOCK"))trigger=FPV_SCOPE_LOCK;
    else if(*args&&strcmp(args,"NOW"))blocks=0;
    if(blocks<1||blocks>FPV_SCOPE_MAX) {fpv_message("SCOPE ERROR use SCOPE [1..64] [NOW|RF|LOCK] or SCOPE OFF\n");return;}
    if(fpv_blob_busy()||fpv_scope_blocks) {fpv_message("SCOPE ERROR busy\n");return;}
    if(!fpv_blob_room()) {fpv_message("SCOPE ERROR memory\n");return;}
    fpv_scope_blocks=blocks;fpv_scope_kept=0;fpv_scope_trigger=trigger;fpv_scope_seen=0;
    fpv_message(trigger==FPV_SCOPE_RF?"SCOPE ARMED RF\n":trigger==FPV_SCOPE_LOCK?"SCOPE ARMED LOCK\n":"SCOPE ARMED NOW\n");
}
/* Once per capture block while armed. fresh: the decoder ran its
 * discriminator on this block, so its bins belong to these samples. */
static void fpv_scope_block(vf_t *video,const uint32_t *capture,unsigned words,bool fresh,uint32_t gap) {
    unsigned nb=words/video->B;
    if(nb!=FPV_SCOPE_BINS) {fpv_scope_blocks=0;fpv_message("SCOPE ERROR block size\n");return;}
    if(!fpv_scope_kept) {
        if(fpv_scope_trigger==FPV_SCOPE_RF) {
            /* Start on the second block running with a carrier; the first may hold only its beginning. */
            fpv_scope_seen=fpv_probe_carrier(capture,words,NULL)>=FPV_PROBE_ON?fpv_scope_seen+1:0;
            if(fpv_scope_seen<2)return;
        } else if(fpv_scope_trigger==FPV_SCOPE_LOCK&&!video->locked)return;
    }
    if(!fresh) {video->qs=vf_qshift(capture,words);vf_disc(video,capture,nb,video->bins);}
    uint8_t *room=fpv_blob+FPV_BLOB_HEADER;
    if(fpv_scope_blocks==1) {memcpy(room,capture,words*4);memcpy(room+words*4,video->bins,nb*2);}
    else {
        uint8_t *at=room+fpv_scope_kept*(4+nb*2);
        memcpy(at,&gap,4);memcpy(at+4,video->bins,nb*2);
    }
    if(++fpv_scope_kept<fpv_scope_blocks)return;
    unsigned bytes=fpv_scope_blocks==1?words*4+nb*2:fpv_scope_blocks*(4+nb*2);
    char header[FPV_BLOB_HEADER];
    int n=snprintf(header,sizeof(header),"SCOPE %u %u %u %u %u %u %d %d %d %d %d %d %d %lld %u %u %08" PRIx32 "\n",
        fpv_scope_blocks,words,nb,fpv_carrier,fpv_gain,video->qs,video->locked,video->vlocked,video->locked?video->std:0,video->pol,
        (int)video->tip16,(int)video->blank16,(int)video->T16,(long long)(video->pred-video->blk0),video->lineno,bytes,
        esp_rom_crc32_le(0,room,bytes));
    fpv_blob_send(header,n,bytes);
    fpv_scope_blocks=0;
}
/* GRAB: the picture store as it stands. */
static void fpv_grab_start(void) {
    static EXT_RAM_BSS_ATTR fpv_snapshot_t image;
    if(fpv_blob_busy()||fpv_scope_blocks) {fpv_message("GRAB ERROR busy\n");return;}
    if(!fpv_blob_room()) {fpv_message("GRAB ERROR memory\n");return;}
    image.pixels=fpv_blob+FPV_BLOB_HEADER;
    bool valid=fpv_lcd_grab(&image);
    unsigned bytes=image.height*FPV_WIDTH,stale=0;
    for(unsigned r=0;r<image.height;r++)stale+=image.ages[r]>500;
    char header[FPV_BLOB_HEADER];
    int n=snprintf(header,sizeof(header),"GRAB %u %u %u %u %d %d %u %u %08" PRIx32 "\n",FPV_WIDTH,image.height,image.mhz,image.norm,
        valid,image.synthetic,stale,bytes,esp_rom_crc32_le(0,image.pixels,bytes));
    fpv_blob_send(header,n,bytes);
}

/* SIG and MON: the signal report of fpv_probe.h, once or every so often, and
 * a line for each change of carrier or lock while MON is on. */
static EXT_RAM_BSS_ATTR fpv_probe_t fpv_probe;
static bool fpv_mon,fpv_sig_once,fpv_sig_now;
static unsigned fpv_mon_ms=1000,fpv_evt_count,fpv_evt_skip;
static void fpv_events(unsigned events,int64_t now,const vf_t *video) {
    for(unsigned bit=1;bit<=FPV_EVT_VRESYNC;bit<<=1) {
        if(!(events&bit))continue;
        if(fpv_evt_count>=24) {fpv_evt_skip++;continue;}     /* a flapping lock must not flood the queue */
        fpv_evt_count++;
        char msg[96];unsigned at=(unsigned)(now/1000);
        if(bit==FPV_EVT_RF_ON)snprintf(msg,sizeof(msg),"EVT t_ms=%u RF_ON off_ms=%u\n",at,(unsigned)fpv_probe.last_off_ms);
        else if(bit==FPV_EVT_RF_OFF)snprintf(msg,sizeof(msg),"EVT t_ms=%u RF_OFF on_ms=%u\n",at,(unsigned)fpv_probe.last_on_ms);
        else if(bit==FPV_EVT_HLOCK)snprintf(msg,sizeof(msg),"EVT t_ms=%u HLOCK norm=%d pol=%c rf_on_ms=%u\n",at,video->std,video->pol>0?'H':'L',
            fpv_probe.on?(unsigned)((now-fpv_probe.edge_us)/1000):0);
        else if(bit==FPV_EVT_VLOCK)snprintf(msg,sizeof(msg),"EVT t_ms=%u VLOCK hlock_ms=%u\n",at,(unsigned)((now-fpv_probe.lock_us)/1000));
        else if(bit==FPV_EVT_UNLOCK)snprintf(msg,sizeof(msg),"EVT t_ms=%u UNLOCK held_ms=%u\n",at,(unsigned)fpv_probe.last_held_ms);
        /* A vertical sync passed over: the line it claims, how far that is ahead of the count, lines since the last one taken. */
        else if(bit==FPV_EVT_VREJECT)snprintf(msg,sizeof(msg),"EVT t_ms=%u VREJECT claimed=%u ahead=%u since=%u\n",at,video->vs_ln,video->vs_off,video->since_vs);
        else snprintf(msg,sizeof(msg),"EVT t_ms=%u VRESYNC line=%u ahead=%u\n",at,video->lineno,video->vs_off);
        fpv_message(msg);
    }
}
static void fpv_step(int direction) {
    if(fpv_custom) {fpv_channel=direction<0?FPV_CHANNEL_COUNT-1:0;fpv_custom=false;}
    else fpv_channel=(fpv_channel+FPV_CHANNEL_COUNT+(direction<0?-1:1))%FPV_CHANNEL_COUNT;
}
/* Where the receiver listens against the channel's number, in MHz. A camera
 * transmitter on F3 (5780 MHz) sent its blanking level within 0.1 MHz of that
 * number, its sync tip 1.05 MHz below and white 2.4 MHz above (measured 1 Dec
 * 2026). One MHz above the number puts that at -2.0 to +1.5 MHz, clear of the
 * 5 MHz either side the decoder can follow, and blanking is not on the
 * receiver's own frequency. ESPsoup's 2 MHz below put white at +4.5 MHz:
 * anything brighter folded over and came out black. */
static int fpv_offset=1;
static void fpv_tune(unsigned mhz) {
    fpv_carrier=mhz;
    frequency_mhz=(unsigned)((int)mhz+fpv_offset);
    c5_khz_offset=0;rx_ready=false;
    gain_mode=GAIN_MANUAL;gain_code=fpv_gain;
    prepare_rx();
    fpv_lcd_clear();
    fpv_lcd_status(mhz,0,false,false,fpv_scan);
}
static void fpv_dfu(void) {
    fpv_tx_drain();
    reply("FPV entering ROM downloader\n");
    vTaskDelay(pdMS_TO_TICKS(50));
    /* Loader cleanup adapted from C5VRX by Twotoz and contributors,
     * main/rf.c at 8b60fef0 (GPL-3.0-only); see README and third-party license.
     * Native USB reset alone does not necessarily reset the radio domain. */
    REG_WRITE(DUMP_CTRL,0);
    REG_CLR_BIT(SRAM_OWNER_REG,0x00010f00u);
    (void)esp_wifi_stop();
    REG_SET_FIELD(LP_AON_SYS_CFG_REG,LP_AON_FORCE_DOWNLOAD_BOOT,1);
    esp_restart();
}
/* The decoder's working memory. The capture block has to be 32 KB of internal
 * RAM in one piece. Taken at the start of fpv_run, after the screen and the
 * card had taken theirs, no such piece was left once a card was mounted: the
 * receiver then never started (1 Dec 2026, Touch-LCD-2.8 with a 32 GB card).
 * So it is taken once, before the screen and the card are set up, and kept.
 * The run list is used while searching only; slow memory will do for it. */
enum {FPV_WORDS=8192,FPV_MAXL=24};
static struct {uint32_t *capture;uint8_t *table,*out;int16_t *bins;vf_run_t *runs;} fpv_mem;
static void fpv_release(void) {
    free(fpv_mem.capture);free(fpv_mem.table);free(fpv_mem.out);free(fpv_mem.bins);free(fpv_mem.runs);
    memset(&fpv_mem,0,sizeof(fpv_mem));
}
static bool fpv_reserve(void) {
    if(fpv_mem.capture)return true;
    fpv_mem.capture=heap_caps_malloc(FPV_WORDS*4,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    fpv_mem.table=dm_fast_alloc(4096);
    fpv_mem.out=dm_fast_alloc(FPV_MAXL*(8+FPV_WIDTH));
    fpv_mem.bins=dm_fast_alloc((FPV_WORDS/4+4)*sizeof(int16_t));
    fpv_mem.runs=heap_caps_malloc(384*sizeof(vf_run_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!fpv_mem.runs)fpv_mem.runs=heap_caps_malloc(384*sizeof(vf_run_t),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    if(fpv_mem.capture&&fpv_mem.table&&fpv_mem.out&&fpv_mem.bins&&fpv_mem.runs)return true;
    fpv_release();
    return false;
}
static void fpv_run(void) {
    const unsigned words=FPV_WORDS, maxl=FPV_MAXL;
    if(!fpv_reserve()) {
        char msg[112];
        snprintf(msg,sizeof(msg),"FPV ERROR decoder allocation: internal free %u, largest piece %u\n",
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        reply(msg);return;
    }
    uint32_t *capture=fpv_mem.capture;
    uint8_t *table=fpv_mem.table,*out=fpv_mem.out;
    int16_t *bins=fpv_mem.bins;
    vf_run_t *runs=fpv_mem.runs;
    memcpy(table,vf_atan_tab,4096);
    fpv_tune(fpv_custom?fpv_carrier:fpv_channels[fpv_channel].mhz);
    fpv_message("FPV prototype 0.5 controls/RF commands: STATUS BOARD GRAB SIG MON ON|OFF|ms SCOPE [n] [RF|LOCK] SDSTATUS SNAP REC LIVE|LOG|OFF REC EVERY 10..3600 SDVERIFY FREQ MHz OFFSET -5..5 SCAN NEXT PREV NORM 0|1|2 GAIN n HOT 0|1 LCDHZ 1..20 TEST ON|OFF CONSOLE DFU\n");
    bool quit=false;
    int64_t status_at=0;
    while(!quit) {
        vf_t video={.fin=20000000,.D=2,.px=FPV_WIDTH,.std_force=fpv_norm,.sel=1,.rate_Bps=0,.dump_hot=fpv_hot};
        vf_init(&video);video.tab=table;video.bins=bins;video.runs=runs;video.maxruns=384;
        fpv_probe_start(&fpv_probe,&video,esp_timer_get_time());
        if(fpv_scope_blocks&&fpv_scope_kept) {fpv_scope_blocks=0;fpv_message("SCOPE ERROR retuned\n");}
        cont_t engine;
        cont_start(&engine,2,capture,words);
        int64_t started=esp_timer_get_time(),ui_at=0,yield_at=0,level_at=0;
        uint32_t filtered_power=0;bool have_level=false;int rf_db10=-990;
        bool retune=false,report=false,dfu=false;
        uint64_t dsp_us=0,image_us=0,previous_lost=0,previous_dsp=0,previous_image=0;
        uint64_t previous_copy=0,previous_wait=0,previous_render=0,previous_bytes=0;
        uint64_t previous_disc=0,previous_sync_cyc=0,previous_slice=0;
        uint32_t previous_blocks=0,previous_frames=fpv_lcd_frames(),previous_lines=fpv_lcd_line_count();
        uint32_t previous_sync=0,previous_relocks=0;
        int64_t previous_stats=esp_timer_get_time();
        fpv_lcd_metrics(&previous_render,&previous_bytes);
        uint32_t good_at=0,scan_points=0,scan_bad=0;
        while(!retune&&!quit) {
            if(!cont_next(&engine)) {fpv_message("FPV ERROR capture timeout\n");break;}
            int64_t dsp_start=esp_timer_get_time();
            uint64_t disc_before=video.cyc_disc;
            unsigned count=vf_block(&video,capture,words,engine.blk_gap,engine.blk_t0,out,maxl);
            int64_t dsp_end=esp_timer_get_time();
            bool fresh=video.cyc_disc!=disc_before;
            if(fpv_scope_blocks) {fpv_scope_block(&video,capture,words,fresh,engine.blk_gap);fresh=fresh||!fpv_scope_blocks||fpv_scope_kept;}
            if(fpv_mon||fpv_sig_once) {
                unsigned events=fpv_probe_block(&fpv_probe,capture,words,&video,fresh,out,count,dsp_end);
                if(events&&fpv_mon)fpv_events(events,dsp_end,&video);
            }
            fpv_lcd_lines(out,count,FPV_WIDTH);
            if(fpv_scan) {      /* picture points far below black or far above white: a folded or aliased signal */
                for(unsigned r=0;r<count;r++) {
                    const uint8_t *record=out+r*(VF_REC+FPV_WIDTH);
                    if((record[2]&(VF_F_VLOCK|VF_F_VBI))!=VF_F_VLOCK)continue;
                    for(unsigned x=4;x<FPV_WIDTH;x+=8) {uint8_t b=record[VF_REC+x];scan_points++;scan_bad+=b<48||b>=250;}
                }
            }
            dsp_us+=dsp_end-dsp_start;image_us+=esp_timer_get_time()-dsp_end;
            fpv_tx_service();
            int64_t now=esp_timer_get_time();
            if(now-level_at>=250000) {
                uint32_t power=fpv_iq_ac_power(capture,words);
                filtered_power=have_level?(filtered_power*3+power)/4:power;have_level=true;
                rf_db10=filtered_power?(dm_db100(filtered_power)-dm_db100(524288))/10:-990;
                if(rf_db10< -990)rf_db10=-990;
                if(rf_db10>0)rf_db10=0;
                fpv_lcd_signal(rf_db10,fpv_gain);level_at=now;
            }
            if(now-ui_at>50000) {fpv_lcd_status(fpv_carrier,video.std,video.locked,video.vlocked,fpv_scan);ui_at=now;}
            // LCD runs at priority 2 and blocks on DMA; it no longer needs us
            // to sleep after every few capture blocks. Let idle run occasionally.
            if(now-yield_at>250000) {vTaskDelay(1);yield_at=now;}
            char line[128];unsigned value;char extra;int offset;
            int button=fpv_lcd_button();
            if(button==FPV_KEY_PREV||button==FPV_KEY_NEXT) {
                fpv_scan=false;fpv_step(button==FPV_KEY_PREV?-1:1);
                retune=true;
            } else if(button==FPV_KEY_SCAN) {fpv_scan=!fpv_scan;if(fpv_scan)fpv_custom=false;retune=true;}
            else if(button==FPV_KEY_SNAP||button==FPV_KEY_AUTO) {
                const char *command=button==FPV_KEY_SNAP?"SNAP":fpv_sd_mode()?"REC OFF":"REC LIVE";
                char msg[448];fpv_sd_command(command,msg,sizeof(msg));fpv_message(msg);
                if(!strncmp(msg,"SD ERROR",8))fpv_lcd_notice("SD UNAVAILABLE");
                else fpv_lcd_notice(button==FPV_KEY_SNAP?"SNAP REQUESTED":fpv_sd_mode()?"AUTO RECORD ON":"AUTO RECORD OFF");
            }
            fpv_lcd_housekeeping();
            if(burst_serial_poll_run_line(line,sizeof(line))) {
                if(!line[0])continue; // Accept the bench portal's CRLF termination.
                char sd_reply[448];
                if(fpv_sd_command(line,sd_reply,sizeof(sd_reply)))fpv_message(sd_reply);
                else if(fpv_lcd_command(line,sd_reply,sizeof(sd_reply)))fpv_message(sd_reply);
                else if((!strcmp(line,"DFU")||!strcmp(line,"dfu")||!strcmp(line,"CONSOLE"))&&!fpv_sd_idle())fpv_message("SD ERROR REC OFF and wait for idle before CONSOLE/DFU\n");
                else if(!strcmp(line,"DFU")||!strcmp(line,"dfu")) {dfu=true;retune=true;}
                else if(!strcmp(line,"STATUS"))report=true;
                else if(!strcmp(line,"GRAB"))fpv_grab_start();
                else if(!strncmp(line,"SCOPE",5)&&(!line[5]||line[5]==' '))fpv_scope_command(line+5);
                else if(!strcmp(line,"SIG")) {
                    if(fpv_mon)fpv_sig_now=true;
                    else {fpv_probe_start(&fpv_probe,&video,now);fpv_sig_once=true;}
                } else if(!strcmp(line,"MON OFF")) {fpv_mon=false;fpv_message("MON OFF\n");}
                else if(!strcmp(line,"MON ON")||(sscanf(line,"MON %u %c",&value,&extra)==1&&value>=100&&value<=10000)) {
                    if(strcmp(line,"MON ON"))fpv_mon_ms=value;
                    if(!fpv_mon)fpv_probe_start(&fpv_probe,&video,now);
                    fpv_mon=true;fpv_evt_count=fpv_evt_skip=0;
                    char msg[32];snprintf(msg,sizeof(msg),"MON ON ms=%u\n",fpv_mon_ms);fpv_message(msg);
                }
                else if(!strcmp(line,"SCAN")) {fpv_scan=true;fpv_custom=false;retune=true;}
                else if(!strcmp(line,"STOP")) {fpv_scan=false;}
                else if(!strcmp(line,"NEXT")||!strcmp(line,"PREV")) {
                    fpv_scan=false;fpv_step(!strcmp(line,"NEXT")?1:-1);retune=true;
                } else if(sscanf(line,"FREQ %u %c",&value,&extra)==1&&value>=4792&&value<=5990) {
                    fpv_scan=false;fpv_carrier=value;retune=true;
                    fpv_custom=true;
                } else if(sscanf(line,"NORM %u %c",&value,&extra)==1&&value<=2) {fpv_norm=value;retune=true;}
                else if(sscanf(line,"OFFSET %d %c",&offset,&extra)==1&&offset>=-5&&offset<=5) {fpv_offset=offset;retune=true;}
                else if(sscanf(line,"GAIN %u %c",&value,&extra)==1&&value<=gain_max()) {fpv_gain=value;retune=true;}
                else if(sscanf(line,"HOT %u %c",&value,&extra)==1&&value<=1) {
                    fpv_hot=value;video.dump_hot=value;
                    fpv_message(value?"FPV HOT 1\n":"FPV HOT 0\n");
                }
                else if(!strcmp(line,"TEST ON")||!strcmp(line,"TEST OFF")) {fpv_pattern=!strcmp(line,"TEST ON");fpv_lcd_test(fpv_pattern);fpv_message(fpv_pattern?"FPV TEST ON\n":"FPV TEST OFF\n");}
                else if(sscanf(line,"LCDHZ %u %c",&value,&extra)==1&&value>=1&&value<=20) {fpv_lcd_refresh(value);fpv_message("FPV LCDHZ OK\n");}
                else if(!strcmp(line,"CONSOLE"))quit=true;
                else fpv_message("FPV ERROR unknown command\n");
            }
            if(video.locked&&video.vlocked&&video.l_sync>=80) {
                if(!good_at) {good_at=(uint32_t)((now-started)/1000)+1;scan_points=scan_bad=0;}
                /* A lock stops the search only with a picture that is mostly between black and white. A
                 * channel beside the transmitter's locks too, with the bright parts folded over. */
                if(fpv_scan&&((now-started)/1000+1-good_at)>100&&scan_points>=400&&scan_bad*10<scan_points) {fpv_scan=false;report=true;}
            } else good_at=0;
            if(fpv_scan&&now-started>450000) {fpv_channel=(fpv_channel+1)%FPV_CHANNEL_COUNT;retune=true;}
            /* The report waits while a picture or scope capture is leaving, so its line is not lost behind it. */
            if((fpv_mon||fpv_sig_once)&&!fpv_blob_busy()&&
               (fpv_sig_now||now-fpv_probe.i.since_us>=(fpv_sig_once&&!fpv_mon?500000:(int64_t)fpv_mon_ms*1000))) {
                static EXT_RAM_BSS_ATTR char sig[900];
                fpv_probe_report(&fpv_probe,&video,sig,sizeof(sig),now,fpv_carrier,fpv_gain,rf_db10);
                fpv_message(sig);
                if(fpv_evt_skip) {snprintf(sig,sizeof(sig),"EVT skipped=%u\n",fpv_evt_skip);fpv_message(sig);}
                fpv_probe_clear(&fpv_probe,&video,now);
                fpv_evt_count=fpv_evt_skip=0;fpv_sig_once=fpv_sig_now=false;
            }
            if(now-status_at>2000000||report) {
                uint64_t render,bytes;fpv_lcd_metrics(&render,&bytes);
                uint32_t blocks=engine.blocks-previous_blocks;
                uint64_t lost=engine.lost-previous_lost,total=(uint64_t)blocks*words+lost;
                uint32_t lcd_frames=fpv_lcd_frames(),lcd_lines=fpv_lcd_line_count();
                uint32_t elapsed=(uint32_t)(now-previous_stats);
                char msg[640];
                snprintf(msg,sizeof(msg),"FPV mhz=%u lo=%u norm=%u hlock=%d vlock=%d scan=%d test=%d hot=%u rf_db10=%d gain=%u sync=%" PRIu32 " lines=%" PRIu32 " lcd=%" PRIu32 " duty_permille=%u lost=%" PRIu64 " dt_us=%" PRIu32 " hz10=%u lps=%u copy_us=%u wait_us=%u dsp_us=%u disc_us=%u sync_us=%u slice_us=%u image_us=%u render_us=%u spi_bytes=%u relocks=%" PRIu32 " tx_drop=%u internal=%u psram=%u\n",
                    fpv_carrier,(unsigned)frequency_mhz,video.std,video.locked,video.vlocked,fpv_scan,fpv_pattern,
                    fpv_hot,rf_db10,fpv_gain,video.l_sync-previous_sync,lcd_lines,lcd_frames,
                    total?(unsigned)((uint64_t)blocks*words*1000/total):0,lost,elapsed,
                    elapsed?(unsigned)((uint64_t)(lcd_frames-previous_frames)*10000000/elapsed):0,
                    elapsed?(unsigned)((uint64_t)(lcd_lines-previous_lines)*1000000/elapsed):0,
                    (unsigned)((engine.copy_cyc-previous_copy)/240),
                    (unsigned)((engine.wait_cyc-previous_wait)/240),
                    (unsigned)(dsp_us-previous_dsp),
                    (unsigned)((video.cyc_disc-previous_disc)/240),
                    (unsigned)((video.cyc_sync-previous_sync_cyc)/240),
                    (unsigned)((video.cyc_slice-previous_slice)/240),
                    (unsigned)(image_us-previous_image),
                    (unsigned)(render-previous_render),(unsigned)(bytes-previous_bytes),
                    video.relocks-previous_relocks,fpv_tx_drops,
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
                fpv_message(msg);status_at=now;report=false;
                fpv_sd_command("SDSTATUS",msg,sizeof(msg));fpv_message(msg);
                previous_blocks=engine.blocks;previous_lost=engine.lost;
                previous_dsp=dsp_us;previous_image=image_us;
                previous_disc=video.cyc_disc;previous_sync_cyc=video.cyc_sync;previous_slice=video.cyc_slice;
                previous_copy=engine.copy_cyc;previous_wait=engine.wait_cyc;
                previous_render=render;previous_bytes=bytes;
                previous_frames=lcd_frames;previous_lines=lcd_lines;
                previous_sync=video.l_sync;previous_relocks=video.relocks;previous_stats=now;
            }
        }
        cont_stop(&engine);
        if(dfu)fpv_dfu();
        if(!quit) {
            unsigned mhz=fpv_custom?fpv_carrier:fpv_channels[fpv_channel].mhz;
            fpv_tune(mhz);

            vTaskDelay(1);
        }
    }
    fpv_tx_drain();
    fpv_release();                       /* the console's own tools want the memory; TV takes it again */
    fpv_lcd_status(fpv_carrier,0,false,false,false);
}
