/* SPDX-License-Identifier: GPL-3.0-only
 * Bring-up harness: runs the real fpv_lcd.c and fpv_sd.c against the board
 * with a synthetic picture, so the panel, bars, touch zones and BOOT can be
 * checked without the receiver. A tap on the left or right third steps through
 * the hint screen, a synthetic live picture and the test bars; every key is
 * printed as KEY <name>. Commands: BOARD FLIP BARS LIVE IDLE TEST STATUS
 * SDSTATUS DFU. */
#include <stdio.h>
#include <string.h>
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "esp_rom_uart.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "soc/lp_aon_reg.h"
#include "soc/soc.h"
#include "fpv_controls.h"
#include "fpv_lcd.h"
#include "fpv_sd.h"

static void say(const char *text) {usb_serial_jtag_write_bytes(text,strlen(text),pdMS_TO_TICKS(50));}
/* One NTSC field: a ramp, a moving bar and a frame, in the decoder's 64..213 range. */
static void field(unsigned phase) {
    static uint8_t records[8*(8+FPV_WIDTH)];
    for(unsigned row=0;row<240;row+=8) {
        for(unsigned i=0;i<8;i++) {
            uint8_t *r=records+i*(8+FPV_WIDTH);unsigned y=row+i,line=22+y;
            memset(r,0,8);r[0]=(uint8_t)line;r[1]=(uint8_t)(line>>8);r[2]=8|32;
            for(unsigned x=0;x<FPV_WIDTH;x++) {
                unsigned v=64+x*149/127;
                if(y<2||y>=238||x<1||x>=127)v=213;
                else if(y==16||y==223)v=64;
                else if((x+phase)%64<4)v=64;
                r[8+x]=(uint8_t)v;
            }
        }
        fpv_lcd_lines(records,8,FPV_WIDTH);
    }
}
void app_main(void) {
    esp_rom_output_tx_one_char('\n');
    esp_err_t e=nvs_flash_init();
    if(e==ESP_ERR_NVS_NO_FREE_PAGES||e==ESP_ERR_NVS_NEW_VERSION_FOUND) {nvs_flash_erase();e=nvs_flash_init();}
    usb_serial_jtag_driver_config_t usb={.tx_buffer_size=1024,.rx_buffer_size=256};
    usb_serial_jtag_driver_install(&usb);
    char msg[448];
    e=fpv_lcd_init();
    snprintf(msg,sizeof(msg),"BRINGUP lcd_init=%d\n",(int)e);say(msg);
    static const char *const names[]={"","PREV","NEXT","SNAP","AUTO","SCAN"};
    enum {IDLE,LIVE,PATTERN} mode=IDLE;
    char line[64];unsigned used=0,phase=0;int64_t field_at=0,report_at=0;
    for(;;) {
        int64_t now=esp_timer_get_time();
        if(mode==LIVE&&now-field_at>=66000) {field(phase+=2);field_at=now;}
        fpv_lcd_status(5805,mode==LIVE?2:0,mode==LIVE,mode==LIVE,mode==IDLE);
        fpv_lcd_signal(-234,50);
        int key=fpv_lcd_button();
        if(key) {
            snprintf(msg,sizeof(msg),"KEY %s\n",names[key]);say(msg);fpv_lcd_notice(names[key]);
            /* Left and right taps walk through the three screens without a host. */
            if(key==FPV_KEY_NEXT)mode=(mode+1)%3;
            else if(key==FPV_KEY_PREV)mode=(mode+2)%3;
            fpv_lcd_test(mode==PATTERN);
        }
        fpv_lcd_housekeeping();
        if(now-report_at>=5000000) {fpv_lcd_command("BOARD",msg,sizeof(msg));say(msg);report_at=now;}
        char c;
        while(usb_serial_jtag_read_bytes(&c,1,0)==1) {
            if(c!='\n'&&c!='\r') {if(used<sizeof(line)-1)line[used++]=c;continue;}
            line[used]=0;used=0;
            if(!line[0])continue;
            if(fpv_lcd_command(line,msg,sizeof(msg))||fpv_sd_command(line,msg,sizeof(msg)))say(msg);
            else if(!strcmp(line,"LIVE")) {mode=LIVE;fpv_lcd_test(false);say("OK LIVE\n");}
            else if(!strcmp(line,"IDLE")) {mode=IDLE;fpv_lcd_test(false);say("OK IDLE\n");}
            else if(!strcmp(line,"TEST")) {mode=PATTERN;fpv_lcd_test(true);say("OK TEST\n");}
            else if(!strcmp(line,"STATUS")) {
                snprintf(msg,sizeof(msg),"BRINGUP mode=%d frames=%u lines=%u internal=%u psram=%u\n",mode,
                    (unsigned)fpv_lcd_frames(),(unsigned)fpv_lcd_line_count(),
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
                say(msg);
            } else if(!strcmp(line,"DFU")) {
                say("entering ROM downloader\n");vTaskDelay(pdMS_TO_TICKS(100));
                REG_SET_FIELD(LP_AON_SYS_CFG_REG,LP_AON_FORCE_DOWNLOAD_BOOT,1);esp_restart();
            } else say("ERR unknown\n");
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
