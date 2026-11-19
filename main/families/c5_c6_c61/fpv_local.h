/* SPDX-License-Identifier: GPL-3.0-only
 * Standalone Waveshare prototype using ESPsoup's existing capture and DSP.
 * The finite-dump path deliberately avoids MODEM_DIAG GPIO outputs: this
 * board has too few unclaimed pads for the stock eight-pad PARLIO routing.
 * Gaps are counted by cont_t; this is NOT sample-gapless reception.
 */
#include "fpv_lcd.h"
#include "esp_system.h"
#include "soc/lp_aon_reg.h"
#include "fpv_channels.h"

static unsigned fpv_channel, fpv_carrier=5805, fpv_norm, fpv_gain=50;
static bool fpv_scan=true, fpv_pattern, fpv_console;
static void fpv_tune(unsigned mhz) {
    fpv_carrier=mhz;
    frequency_mhz=mhz-2; // ESPsoup's documented offset avoids the DC notch.
    c5_khz_offset=0; rx_ready=false;
    prepare_rx(); gain_command("GAIN MANUAL 50");
    fpv_lcd_clear();
    fpv_lcd_status(mhz,0,false,false,fpv_scan);
}
static void fpv_dfu(void) {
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
static void fpv_run(void) {
    const unsigned words=8192, maxl=24;
    uint32_t *capture=heap_caps_malloc(words*4,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    uint8_t *table=dm_fast_alloc(4096), *out=dm_fast_alloc(maxl*(8+FPV_WIDTH));
    int16_t *bins=dm_fast_alloc((words/4+4)*sizeof(int16_t));
    vf_run_t *runs=heap_caps_malloc(384*sizeof(vf_run_t),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    if(!capture||!table||!out||!bins||!runs) {reply("FPV ERROR decoder allocation\n");free(capture);free(table);free(out);free(bins);free(runs);return;}
    memcpy(table,vf_atan_tab,4096);
    fpv_tune(fpv_channels[fpv_channel].mhz);
    reply("FPV prototype 0.1 dump20 grayscale128 commands: STATUS FREQ MHz SCAN NEXT PREV NORM 0|1|2 GAIN 0..80 TEST ON|OFF CONSOLE DFU\n");
    bool quit=false;
    int64_t status_at=0;
    while(!quit) {
        vf_t video={.fin=20000000,.D=2,.px=FPV_WIDTH,.std_force=fpv_norm,.sel=1,.rate_Bps=0};
        vf_init(&video);video.tab=table;video.bins=bins;video.runs=runs;video.maxruns=384;
        cont_t engine;
        cont_start(&engine,2,capture,words);
        int64_t started=esp_timer_get_time(), ui_at=0, yield_at=0;
        bool retune=false, report=false, dfu=false;
        uint32_t good_at=0;
        while(!retune&&!quit) {
            if(!cont_next(&engine)) {reply("FPV ERROR capture timeout\n");break;}
            unsigned count=vf_block(&video,capture,words,engine.blk_gap,engine.blk_t0,out,maxl);
            fpv_lcd_lines(out,count,FPV_WIDTH);
            int64_t now=esp_timer_get_time();
            if(now-ui_at>50000) {fpv_lcd_status(fpv_carrier,video.std,video.locked,video.vlocked,fpv_scan);ui_at=now;}
            // Give the SPI task CPU time. Capture gaps are tracked explicitly.
            if(now-yield_at>2000) {vTaskDelay(1);yield_at=now;}
            char line[128];unsigned value;char extra;
            int button=fpv_lcd_button();
            if(button==-1||button==1) {
                fpv_scan=false;fpv_channel=(fpv_channel+FPV_CHANNEL_COUNT+(button<0?-1:1))%FPV_CHANNEL_COUNT;
                retune=true;
            } else if(button==2) {fpv_scan=!fpv_scan;retune=true;}
            if(burst_serial_poll_run_line(line,sizeof(line))) {
                if(!line[0])continue; // Accept the bench portal's CRLF termination.
                if(!strcmp(line,"DFU")||!strcmp(line,"dfu")) {dfu=true;retune=true;}
                else if(!strcmp(line,"STATUS"))report=true;
                else if(!strcmp(line,"SCAN")) {fpv_scan=true;retune=true;}
                else if(!strcmp(line,"STOP")) {fpv_scan=false;}
                else if(!strcmp(line,"NEXT")||!strcmp(line,"PREV")) {
                    fpv_scan=false;fpv_channel=(fpv_channel+FPV_CHANNEL_COUNT+(!strcmp(line,"NEXT")?1:-1))%FPV_CHANNEL_COUNT;retune=true;
                } else if(sscanf(line,"FREQ %u %c",&value,&extra)==1&&value>=4792&&value<=5990) {
                    fpv_scan=false;fpv_carrier=value;retune=true;
                    // A custom frequency is handled after stopping the capture.
                    fpv_channel=FPV_CHANNEL_COUNT;
                } else if(sscanf(line,"NORM %u %c",&value,&extra)==1&&value<=2) {fpv_norm=value;retune=true;}
                else if(sscanf(line,"GAIN %u %c",&value,&extra)==1&&value<=80) {fpv_gain=value;retune=true;}
                else if(!strcmp(line,"TEST ON")||!strcmp(line,"TEST OFF")) {fpv_pattern=!strcmp(line,"TEST ON");fpv_lcd_test(fpv_pattern);}
                else if(!strcmp(line,"CONSOLE")) {fpv_console=true;quit=true;}
                else reply("FPV ERROR unknown command\n");
            }
            if(video.locked&&video.vlocked&&video.l_sync>=80) {
                if(!good_at)good_at=(uint32_t)((now-started)/1000)+1;
                if(fpv_scan&&((now-started)/1000+1-good_at)>100) {fpv_scan=false;report=true;}
            } else good_at=0;
            if(fpv_scan&&now-started>450000) {fpv_channel=(fpv_channel+1)%FPV_CHANNEL_COUNT;retune=true;}
            if(now-status_at>2000000||report) {
                // Stop before serial output so USB backpressure never owns dump RAM.
                cont_stop(&engine);
                char msg[320];
                uint64_t total=(uint64_t)engine.blocks*words+engine.lost;
                unsigned duty=total?(unsigned)((uint64_t)engine.blocks*words*1000/total):0;
                snprintf(msg,sizeof(msg),"FPV mhz=%u norm=%u hlock=%d vlock=%d scan=%d sync=%" PRIu32 " lines=%" PRIu32 " lcd=%" PRIu32 " duty_permille=%u lost=%" PRIu64 " internal=%u psram=%u\n",
                    fpv_carrier,video.std,video.locked,video.vlocked,fpv_scan,video.l_sync,fpv_lcd_line_count(),fpv_lcd_frames(),duty,engine.lost,
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
                reply(msg);status_at=now;report=false;
                // Restart cleanly after status. video.have_blk=0 re-acquires timing.
                video.have_blk=0;video.locked=0;video.vlocked=0;video.acq_wait=0;
                cont_start(&engine,2,capture,words);
            }
        }
        cont_stop(&engine);
        if(dfu)fpv_dfu();
        if(!quit) {
            unsigned mhz=fpv_channel<FPV_CHANNEL_COUNT?fpv_channels[fpv_channel].mhz:fpv_carrier;
            fpv_tune(mhz);
            char gain[32];snprintf(gain,sizeof(gain),"GAIN MANUAL %u",fpv_gain);gain_command(gain);
            vTaskDelay(1);
        }
    }
    free(capture);free(table);free(out);free(bins);free(runs);
    fpv_lcd_status(fpv_carrier,0,false,false,false);
}
