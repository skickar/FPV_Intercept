/* SPDX-License-Identifier: GPL-3.0-or-later
 * Waveshare ESP32-C5-LCD-2.73 and ESP32-C5-Touch-LCD-2.8 (fpv_board.h selects).
 * Panel command values adapted from Waveshare's examples (Apache-2.0, see
 * THIRD_PARTY-waveshare-LICENSE). No unbounded table walk.
 * Raw RGB666 avoids the vendor driver's per-transfer RGB565 conversion.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "fpv_lcd.h"
#include <stdbool.h>
#include "fpv_pixels.h"
#include "fpv_sd.h"
#include "fpv_controls.h"
#include "fpv_board.h"
#if FPV_TOUCH
#include "fpv_touch.h"
#include "nvs.h"
#endif
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static esp_lcd_panel_io_handle_t lcd;
static SemaphoreHandle_t done;
static SemaphoreHandle_t spi_gate;
static uint32_t *row_ms;
static uint8_t *row_flags;
static uint8_t *gray, *stripe[2];
#define STRIPE_ROWS 8
#define STRIPE_BYTES (320 * STRIPE_ROWS * 3)
static unsigned refresh_hz=15;
static uint64_t rendered_us, transferred_bytes;
static portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
static unsigned frequency = 5805, standard;
static bool horizontal, vertical, scan, test_pattern;
static int64_t last_line;
static uint32_t frames, line_count;
static uint8_t gray_lut[256];
static int signal_db10;
static unsigned signal_gain;
static int64_t signal_at,notice_until;
static char notice[27];
static bool expander_ok;
#if FPV_TOUCH
/* Single-byte flags: written by one task, read by others on one core. */
static volatile bool bars=true,turned,turned_stored;
static volatile uint8_t touch_zone;
static volatile uint16_t touch_x,touch_y;
static volatile uint32_t touch_edges,touch_contacts;
static bool touch_ok;
static i2c_master_dev_handle_t touch_dev;
static TaskHandle_t touch_handle;
#endif

static bool IRAM_ATTR color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *ev, void *arg) {
    (void)io; (void)ev; (void)arg;
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(done, &wake);
    return wake == pdTRUE;
}
static esp_err_t cmd(int command, const void *data, size_t size) {
    return esp_lcd_panel_io_tx_param(lcd, command, data, size);
}
static esp_err_t exp_write(i2c_master_dev_handle_t dev, uint8_t reg, uint16_t value, unsigned n) {
    uint8_t data[] = {reg, (uint8_t)value, (uint8_t)(value >> 8)};
    return i2c_master_transmit(dev, data, n + 1, 100);
}
static esp_err_t panel_start(void) {
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t ic = {.i2c_port=0, .sda_io_num=FPV_PIN_SDA, .scl_io_num=FPV_PIN_SCL,
        .clk_source=I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt=7, .flags.enable_internal_pullup=true};
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&ic, &bus), "fpv", "I2C bus");
    i2c_master_dev_handle_t dev;
    i2c_device_config_t dc = {.dev_addr_length=I2C_ADDR_BIT_LEN_7, .device_address=0x24, .scl_speed_hz=100000};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dc, &dev), "fpv", "CH32");
#if FPV_TOUCH
    /* This board's CH32V003 registers are one byte wide and the vendor driver
     * never reads them back, so write the three pins this firmware owns.
     * Both resets low with the amplifier off, then release the resets. */
    ESP_RETURN_ON_ERROR(exp_write(dev, 2, FPV_EXIO_OUTPUTS, 1), "fpv", "CH32 mode write");
    ESP_RETURN_ON_ERROR(exp_write(dev, 3, 0, 1), "fpv", "reset low");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(exp_write(dev, 3, FPV_EXIO_RESETS, 1), "fpv", "reset high");
    vTaskDelay(pdMS_TO_TICKS(150));
    i2c_device_config_t tc = {.dev_addr_length=I2C_ADDR_BIT_LEN_7, .device_address=FPV_TOUCH_ADDRESS, .scl_speed_hz=400000};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &tc, &touch_dev), "fpv", "CST3530");
#else
    // Only LCD reset IO0 becomes an output; preserve unrelated expander pins.
    uint8_t reg=2, mode[2];
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(dev, &reg, 1, mode, 2, 100), "fpv", "CH32 mode");
    ESP_RETURN_ON_ERROR(exp_write(dev, 2, (mode[0] | (mode[1]<<8)) | 1, 2), "fpv", "CH32 mode write");
    reg=3; uint8_t levels[2];
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(dev, &reg, 1, levels, 2, 100), "fpv", "CH32 levels");
    uint16_t level=levels[0] | (levels[1]<<8);
    ESP_RETURN_ON_ERROR(exp_write(dev, 3, level & ~1, 2), "fpv", "reset low");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(exp_write(dev, 3, level | 1, 2), "fpv", "reset high");
    vTaskDelay(pdMS_TO_TICKS(120));
#endif
    ESP_RETURN_ON_ERROR(exp_write(dev, 5, 180, 1), "fpv", "backlight");
    expander_ok=true;
    // SD must enter SPI mode before any LCD traffic; never formats the card.
    gpio_set_direction(FPV_PIN_SD_CS, GPIO_MODE_OUTPUT); gpio_set_level(FPV_PIN_SD_CS, 1);
    gpio_set_direction(FPV_PIN_LCD_CS, GPIO_MODE_OUTPUT); gpio_set_level(FPV_PIN_LCD_CS, 1);
    spi_bus_config_t spi = {.sclk_io_num=FPV_PIN_SCLK, .mosi_io_num=FPV_PIN_MOSI, .miso_io_num=FPV_PIN_MISO,
        .quadwp_io_num=-1, .quadhd_io_num=-1, .max_transfer_sz=320*8*3};
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &spi, SPI_DMA_CH_AUTO), "fpv", "SPI");
    fpv_sd_init(spi_gate);
    esp_lcd_panel_io_spi_config_t io = {.dc_gpio_num=FPV_PIN_LCD_DC, .cs_gpio_num=FPV_PIN_LCD_CS, .pclk_hz=40000000,
        .lcd_cmd_bits=8, .lcd_param_bits=8, .spi_mode=0, .trans_queue_depth=2,
        .on_color_trans_done=color_done};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io, &lcd), "fpv", "LCD IO");
    const struct { uint8_t code, n, data[15]; } init[] = {
#if FPV_TOUCH
        /* ST7789 from reset: landscape scan, 18-bit pixels, inverted panel. */
        {0x36,1,{turned?FPV_MADCTL_TURNED:FPV_MADCTL}}, {0x3a,1,{0x66}}, {0x21,0,{0}}
#else
        {0xc0,2,{0x10,0x12}}, {0xc1,1,{0x66}}, {0xc5,3,{0,0x45,0x80}},
        {0x36,1,{0x48}}, {0x3a,1,{0x66}}, {0xb0,1,{0x80}}, {0xb1,1,{0xa0}},
        {0xb4,1,{2}}, {0xb6,3,{0,2,0x3b}},
        {0xe0,15,{0,8,0x19,5,0x16,9,0x35,0x47,0x4a,4,0x0d,0x0c,0x30,0x33,0x0f}},
        {0xe1,15,{0,8,0x19,5,0x16,9,0x35,0x47,0x4a,4,0x0d,0x0c,0x30,0x33,0x0f}},
        {0xe9,1,{0}}, {0xf7,4,{0xa9,0x51,0x2c,0x82}}, {0x21,0,{0}}, {0x34,0,{0}}
#endif
    };
    for (unsigned i=0; i<sizeof(init)/sizeof(init[0]); i++)
        ESP_RETURN_ON_ERROR(cmd(init[i].code,init[i].data,init[i].n), "fpv", "panel init");
    ESP_RETURN_ON_ERROR(cmd(0x11,NULL,0), "fpv", "sleep out");
    vTaskDelay(pdMS_TO_TICKS(120));
    return cmd(0x29,NULL,0);
}

// Five columns, low bit at top. A compact 5x7 status font.
static const uint8_t font[][5] = {
    {0x3e,0x51,0x49,0x45,0x3e},{0,0x42,0x7f,0x40,0},{0x62,0x51,0x49,0x49,0x46},
    {0x22,0x41,0x49,0x49,0x36},{0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},
    {0x3e,0x49,0x49,0x49,0x32},{1,0x71,9,5,3},{0x36,0x49,0x49,0x49,0x36},{0x26,0x49,0x49,0x49,0x3e},
    {0x7e,9,9,9,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
    {0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,9,9,9,1},
    {0x3e,0x41,0x49,0x49,0x7a},{0x7f,8,8,8,0x7f},{0,0x41,0x7f,0x41,0},
    {0x20,0x40,0x41,0x3f,1},{0x7f,8,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},
    {0x7f,2,0x0c,2,0x7f},{0x7f,4,8,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
    {0x7f,9,9,9,6},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,9,0x19,0x29,0x46},
    {0x26,0x49,0x49,0x49,0x32},{1,1,0x7f,1,1},{0x3f,0x40,0x40,0x40,0x3f},
    {0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},
    {0x63,0x14,8,0x14,0x63},{7,8,0x70,8,7},{0x61,0x51,0x49,0x45,0x43}
};
static bool letter_pixel(const char *text,int x,int y,int x0,int y0) {
    x-=x0; y-=y0;
    if (x<0 || y<0 || y>=14) return false;
    unsigned pos=x/12;
    if (pos>=strlen(text) || (x%12)>=10) return false;
    char c=text[pos]; int idx=c>='0'&&c<='9'?c-'0':c>='A'&&c<='Z'?c-'A'+10:-1;
    if(c=='-')return y/2==3;
    return idx>=0 && ((font[idx][(x%12)/2]>>(y/2))&1);
}
/* The panel retains the write cursor across data-only SPI chunks. Set a
 * rectangle once; subsequent -1 commands use the driver's queued DMA path.
 * Two independent buffers are recycled only after their completion callback. */
static void rectangle(int y, int height) {
    uint8_t xa[]={0,0,1,0x3f}, ya[]={(uint8_t)(y>>8),(uint8_t)y,
        (uint8_t)((y+height-1)>>8),(uint8_t)(y+height-1)};
    ESP_ERROR_CHECK(cmd(0x2a,xa,4)); ESP_ERROR_CHECK(cmd(0x2b,ya,4));
}
static void completed(void) {
    if(!xSemaphoreTake(done,pdMS_TO_TICKS(1000)))abort();
}
static void draw_text_area(int y0,int height,const char *text,bool green) {
    rectangle(y0,height);
    for(int y=y0;y<y0+height;y+=STRIPE_ROWS) {
        uint8_t *pixels=stripe[0];
        for(int yy=0;yy<STRIPE_ROWS;yy++)for(int x=0;x<320;x++) {
            unsigned o=(yy*320+x)*3;
            bool ink=letter_pixel(text,x,y+yy,10,y0+(height-14)/2);
            pixels[o]=ink?(green?80:240):4;
            pixels[o+1]=ink?(green?220:180):8;
            pixels[o+2]=ink?80:12;
        }
        ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(lcd,y==y0?0x2c:-1,pixels,STRIPE_BYTES));
        completed();
        portENTER_CRITICAL(&guard);transferred_bytes+=STRIPE_BYTES;portEXIT_CRITICAL(&guard);
    }
}
#if FPV_TOUCH
/* Shown in the empty picture area: the touch zones are otherwise invisible. */
static const char *const hints[]={"TAP LEFT    PREV CHANNEL","TAP RIGHT   NEXT CHANNEL",
    "HOLD LEFT   SCAN ON OFF","TAP MIDDLE  BARS ON OFF","HOLD MIDDLE TURN SCREEN",
    "BOOT  SAVE  HOLD  AUTO"};
static bool hint_pixel(int x,int y) {
    int line=(y-48)/24;
    return y>=48&&line<(int)(sizeof(hints)/sizeof(hints[0]))&&letter_pixel(hints[line],x,y,16,48+line*24);
}
static void touch_edge(void *arg) {
    (void)arg;touch_edges++;
    BaseType_t wake=pdFALSE;
    vTaskNotifyGiveFromISR(touch_handle,&wake);
    if(wake==pdTRUE)portYIELD_FROM_ISR();
}
/* Sleeps until the controller's interrupt; a slow poll covers a missed edge.
 * While a finger is down it samples every 20 ms, and two empty reads end the
 * touch. All touch I2C stays in this task, never in capture or display. */
static void touch_task(void *arg) {
    (void)arg;
    static const uint8_t data[4]={0xd0,0x07,0x00,0x00},end[4]={0xd0,0x00,0x02,0xab};
    unsigned empty=2;
    for(;;) {
        if(empty>=2)ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(250));
        else vTaskDelay(pdMS_TO_TICKS(20));
        uint8_t report[9];uint16_t x,y;
        bool ok=i2c_master_transmit(touch_dev,data,sizeof(data),20)==ESP_OK&&
                i2c_master_receive(touch_dev,report,sizeof(report),20)==ESP_OK;
        if(ok)(void)i2c_master_transmit(touch_dev,end,sizeof(end),20);
        touch_ok=ok;
        if(ok&&fpv_touch_point(report,&x,&y)) {
            empty=0;touch_x=x;touch_y=y;touch_contacts++;
            touch_zone=(uint8_t)fpv_touch_zone(y,turned);
        } else if(empty<2&&++empty==2)touch_zone=FPV_ZONE_NONE;
    }
}
#endif
static void display_task(void *arg) {
    (void)arg;
    uint8_t row[FPV_WIDTH];
    char previous_top[28]="";
#if FPV_TOUCH
    char previous_upper[40]="",previous_lower[48]="";
    bool previous_flip=turned,previous_show=true;
#else
    char previous_rf[28]="",previous_bottom[28]="",previous_sd[28]="";
#endif
    char rf[28]="RF WAITING";
    int64_t meter_at=0;
    bool previous_live=false, previous_pattern=false, initialized=false;
    for (;;) {
        int64_t frame_start=esp_timer_get_time();
        unsigned mhz,norm,hz,gain;bool hl,vl,sc,tp;int64_t last,level_at,until;
        int db10;char hint[27];
        portENTER_CRITICAL(&guard);
        mhz=frequency; norm=standard; hl=horizontal; vl=vertical; sc=scan;
        tp=test_pattern; last=last_line; hz=refresh_hz;
        db10=signal_db10;gain=signal_gain;level_at=signal_at;
        until=notice_until;memcpy(hint,notice,sizeof(hint));
        portEXIT_CRITICAL(&guard);
        bool live=hl&&vl&&frame_start-last<500000;
        char top[28],bottom[28];
        snprintf(top,sizeof(top),"FPV %u MHZ",mhz);
        fpv_sd_ui_t sd;fpv_sd_ui(&sd);int recording=sd.mode;
        if(!level_at||frame_start-level_at>=1500000)snprintf(rf,sizeof(rf),"RF WAITING");
        else if(frame_start-meter_at>=1000000||!meter_at||strcmp(top,previous_top)) {
            int db=db10/10;
            if(db< -99)db=-99;
            if(db>0)db=0;
            snprintf(rf,sizeof(rf),"RF %d DBFS G%u",db,gain%1000);
            meter_at=frame_start;
        }
#if !FPV_TOUCH
        char sd_line[28];
        if(frame_start<until)snprintf(sd_line,sizeof(sd_line),"%s",hint);
        else if(!sd.ready||sd.error)snprintf(sd_line,sizeof(sd_line),"SD UNAVAILABLE");
        else if(sd.outstanding)snprintf(sd_line,sizeof(sd_line),"SAVING %u QUEUED",sd.outstanding);
        else if(recording==1)snprintf(sd_line,sizeof(sd_line),"AUTO %uS SAVED %u",sd.seconds%10000,sd.saved%10000000);
        else if(recording==2)snprintf(sd_line,sizeof(sd_line),"LOG 2FPS SAVED %u",sd.saved%10000000);
        else snprintf(sd_line,sizeof(sd_line),"BOOT SAVE HOLD AUTO");
#endif
        snprintf(bottom,sizeof(bottom),"%s",tp?(recording?"TEST RECORDING":"TEST PATTERN"):sc?"SCANNING":live?(recording?(norm==2?"NTSC RECORDING":"PAL RECORDING"):(norm==2?"NTSC LIVE":"PAL LIVE")):"NO VIDEO LOCK");
#if FPV_TOUCH
        /* 320 x 240 landscape: one bar above and one below the picture. With
         * the bars hidden a live picture uses every row; without a picture
         * the bars always show. Picture rows keep their screen position, so
         * the bars cover the outer 16 rows instead of shifting the image. */
        bool flip=turned,show=bars||!(live||tp);
        unsigned picture_y=show?16:0,picture_rows=show?208:240,source_row=picture_y;
        char upper[40],lower[48];
        snprintf(upper,sizeof(upper),"%u MHZ %s",mhz%10000,rf);
        if(frame_start<until)snprintf(lower,sizeof(lower),"%s",hint);
        else if(sd.outstanding)snprintf(lower,sizeof(lower),"SAVING %u QUEUED",sd.outstanding);
        else if(recording)snprintf(lower,sizeof(lower),"%s SAVED %u",bottom,sd.saved%10000000);
        else snprintf(lower,sizeof(lower),"%s %s",bottom,!sd.ready||sd.error?"NO SD":"SD OK");
        xSemaphoreTake(spi_gate,portMAX_DELAY);
        bool redraw=!initialized||flip!=previous_flip||show!=previous_show;
        if(flip!=previous_flip) {
            uint8_t scan=flip?FPV_MADCTL_TURNED:FPV_MADCTL;
            ESP_ERROR_CHECK(cmd(0x36,&scan,1));
        }
        if(redraw)previous_upper[0]=previous_lower[0]=1; // matches no status text
        if(show&&strcmp(upper,previous_upper)) {draw_text_area(0,16,upper,true);strcpy(previous_upper,upper);}
        if(show&&strcmp(lower,previous_lower)) {draw_text_area(224,16,lower,live);strcpy(previous_lower,lower);}
        strcpy(previous_top,top);previous_flip=flip;previous_show=show;
#else
        const unsigned picture_y=40,picture_rows=240,source_row=0;
        xSemaphoreTake(spi_gate,portMAX_DELAY);
        bool redraw=!initialized;
        if(!initialized) {draw_text_area(0,40,"",false);draw_text_area(280,40,"",false);}
        if(strcmp(top,previous_top)) {draw_text_area(4,16,top,true);strcpy(previous_top,top);}
        if(strcmp(rf,previous_rf)) {draw_text_area(22,16,rf,true);strcpy(previous_rf,rf);}
        if(strcmp(bottom,previous_bottom)) {draw_text_area(282,16,bottom,live);strcpy(previous_bottom,bottom);}
        if(strcmp(sd_line,previous_sd)) {draw_text_area(302,16,sd_line,sd.ready&&!sd.error);strcpy(previous_sd,sd_line);}
#endif
        if(live||tp||redraw||previous_live!=live||previous_pattern!=tp) {
            rectangle(picture_y,picture_rows);
            unsigned queued=0, chunks=0;
            uint64_t render_sum=0;
            for(unsigned y0=0;y0<picture_rows;y0+=STRIPE_ROWS,chunks++) {
                if(queued==2) {completed();queued--;}
                uint8_t *pixels=stripe[chunks&1];
                int64_t render_start=esp_timer_get_time();
                for(unsigned y=0;y<STRIPE_ROWS;y++) {
                    if(live&&!tp) {
                        unsigned line=source_row+y0+y;
                        unsigned sy=norm==2?line:line*6/5;
                        portENTER_CRITICAL(&guard);
                        memcpy(row,gray+sy*FPV_WIDTH,FPV_WIDTH);
                        portEXIT_CRITICAL(&guard);
                        fpv_expand_row(pixels+y*320*3,row,gray_lut);
                    } else {
                        for(unsigned x=0;x<320;x++) {
                            uint8_t v=tp?(uint8_t)((x/40)*36)&0xfc:12;
#if FPV_TOUCH
                            if(!tp&&hint_pixel((int)x,(int)(source_row+y0+y)))v=120;
#endif
                            unsigned o=(y*320+x)*3;
                            pixels[o]=pixels[o+1]=pixels[o+2]=v;
                        }
                    }
                }
                render_sum+=esp_timer_get_time()-render_start;
                ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(lcd,chunks? -1:0x2c,pixels,STRIPE_BYTES));
                queued++;
            }
            while(queued) {completed();queued--;}
            portENTER_CRITICAL(&guard);
            frames++;rendered_us+=render_sum;transferred_bytes+=320*picture_rows*3;
            portEXIT_CRITICAL(&guard);
            initialized=true;previous_live=live;previous_pattern=tp;
        }
        xSemaphoreGive(spi_gate); // all LCD DMA completed before SD can use SPI
        fpv_sd_service(); // copies only; filesystem work belongs to the writer
        // Higher-priority display work blocks on DMA, allowing capture to run.
        // Wait for a frame deadline, not for a tick after every stripe.
        int64_t left=1000000/hz-(esp_timer_get_time()-frame_start);
        if(left>0)vTaskDelay(pdMS_TO_TICKS((left+999)/1000));
        else vTaskDelay(1);
    }
}
esp_err_t fpv_lcd_init(void) {
    gray=heap_caps_calloc(FPV_ROWS,FPV_WIDTH,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    row_ms=heap_caps_calloc(FPV_ROWS,sizeof(*row_ms),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    row_flags=heap_caps_calloc(FPV_ROWS,1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    stripe[0]=heap_caps_malloc(STRIPE_BYTES,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
    stripe[1]=heap_caps_malloc(STRIPE_BYTES,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
    done=xSemaphoreCreateCounting(2,0);
    // No priority inheritance: an LCD waiting for SD must not raise the
    // polling SD writer above RF capture priority. This binary gate protects
    // only the bus; the receiver never waits on it. Equal-priority capture and
    // writer tasks time-slice while card operations are CPU-active.
    spi_gate=xSemaphoreCreateBinary();
    if(spi_gate)xSemaphoreGive(spi_gate);
    if (!gray||!row_ms||!row_flags||!stripe[0]||!stripe[1]||!done||!spi_gate) return ESP_ERR_NO_MEM;
    for (unsigned i=0;i<256;i++) gray_lut[i]=fpv_luma(i)&0xfc;
#if FPV_TOUCH
    nvs_handle_t store;uint8_t saved=0;
    if(nvs_open("fpv",NVS_READONLY,&store)==ESP_OK) {(void)nvs_get_u8(store,"turned",&saved);nvs_close(store);}
    turned=turned_stored=saved!=0;
#endif
    ESP_RETURN_ON_ERROR(panel_start(), "fpv", "panel start");
#if FPV_TOUCH
    gpio_config_t buttons={.pin_bit_mask=1ULL<<FPV_PIN_BOOT,.mode=GPIO_MODE_INPUT,.pull_up_en=1};
#else
    gpio_config_t buttons={.pin_bit_mask=(1ULL<<FPV_PIN_LEFT)|(1ULL<<FPV_PIN_RIGHT)|(1ULL<<FPV_PIN_BOOT),.mode=GPIO_MODE_INPUT,.pull_up_en=1};
#endif
    ESP_RETURN_ON_ERROR(gpio_config(&buttons),"fpv","buttons");
#if FPV_TOUCH
    if(xTaskCreate(touch_task,"fpv_touch",3072,NULL,2,&touch_handle)!=pdPASS)return ESP_ERR_NO_MEM;
    gpio_config_t edge={.pin_bit_mask=1ULL<<FPV_PIN_TOUCH_INT,.mode=GPIO_MODE_INPUT,.pull_up_en=1,.intr_type=GPIO_INTR_NEGEDGE};
    ESP_RETURN_ON_ERROR(gpio_config(&edge),"fpv","touch interrupt");
    ESP_RETURN_ON_ERROR(gpio_install_isr_service(0),"fpv","GPIO interrupts");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(FPV_PIN_TOUCH_INT,touch_edge,NULL),"fpv","touch handler");
#endif
    return xTaskCreate(display_task,"fpv_lcd",4096,NULL,2,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
void fpv_lcd_lines(const uint8_t *p,unsigned n,unsigned width) {
    if(width!=FPV_WIDTH)return;
    for(unsigned i=0;i<n;i++,p+=8+width) {
        int row=fpv_row(p[0]|(p[1]<<8),p[2]);
        if(row<0)continue;
        portENTER_CRITICAL(&guard);
        memcpy(gray+row*FPV_WIDTH,p+8,width);last_line=esp_timer_get_time();line_count++;
        row_ms[row]=(uint32_t)(last_line/1000);row_flags[row]=p[2];
        portEXIT_CRITICAL(&guard);
    }
}
void fpv_lcd_status(unsigned mhz,unsigned norm,bool hl,bool vl,bool scanning) {
    portENTER_CRITICAL(&guard);frequency=mhz;standard=norm;horizontal=hl;vertical=vl;scan=scanning;portEXIT_CRITICAL(&guard);
}
void fpv_lcd_clear(void) {
    portENTER_CRITICAL(&guard);signal_at=0;portEXIT_CRITICAL(&guard);
    // Clear a row at a time; never hold an interrupt mask over the whole PSRAM frame.
    for(unsigned r=0;r<FPV_ROWS;r++) {portENTER_CRITICAL(&guard);memset(gray+r*FPV_WIDTH,64,FPV_WIDTH);row_ms[r]=0;row_flags[r]=0;portEXIT_CRITICAL(&guard);}
}
void fpv_lcd_test(bool enabled) {portENTER_CRITICAL(&guard);test_pattern=enabled;portEXIT_CRITICAL(&guard);}
uint32_t fpv_lcd_frames(void) {portENTER_CRITICAL(&guard);uint32_t v=frames;portEXIT_CRITICAL(&guard);return v;}
uint32_t fpv_lcd_line_count(void) {portENTER_CRITICAL(&guard);uint32_t v=line_count;portEXIT_CRITICAL(&guard);return v;}
int fpv_lcd_button(void) {
    static fpv_keys_t keys=FPV_KEYS_INITIALIZER;
#if FPV_TOUCH
    /* The left and right thirds stand in for the LCD-2.73's side keys. The
     * middle third keeps its own gesture state: a tap shows or hides the
     * bars, a hold turns the picture half a turn. */
    static fpv_keys_t middle=FPV_KEYS_INITIALIZER;
    uint32_t now=(uint32_t)(esp_timer_get_time()/1000);
    unsigned zone=touch_zone;
    int gesture=fpv_keys_poll(&middle,zone==FPV_ZONE_MIDDLE?3:7,now);
    if(gesture==FPV_KEY_SNAP)bars=!bars;
    else if(gesture==FPV_KEY_AUTO)turned=!turned;
    return fpv_keys_poll(&keys,fpv_touch_keys(zone,(unsigned)gpio_get_level(FPV_PIN_BOOT)),now);
#else
    unsigned bits=gpio_get_level(FPV_PIN_LEFT)|(gpio_get_level(FPV_PIN_RIGHT)<<1)|(gpio_get_level(FPV_PIN_BOOT)<<2);
    return fpv_keys_poll(&keys,bits,(uint32_t)(esp_timer_get_time()/1000));
#endif
}
bool fpv_lcd_command(const char *line,char *reply,size_t size) {
    if(!strcmp(line,"BOARD")) {
#if FPV_TOUCH
        snprintf(reply,size,"BOARD %s expander=%d touch=%d turned=%d bars=%d zone=%u x=%u y=%u edges=%" PRIu32 " contacts=%" PRIu32 "\n",
            FPV_BOARD_NAME,expander_ok,touch_ok,turned,bars,touch_zone,touch_x,touch_y,touch_edges,touch_contacts);
#else
        snprintf(reply,size,"BOARD %s expander=%d\n",FPV_BOARD_NAME,expander_ok);
#endif
        return true;
    }
#if FPV_TOUCH
    if(!strcmp(line,"FLIP")) {turned=!turned;snprintf(reply,size,"FPV FLIP %d\n",turned);return true;}
    if(!strcmp(line,"BARS")) {bars=!bars;snprintf(reply,size,"FPV BARS %d\n",bars);return true;}
#endif
    return false;
}
void fpv_lcd_housekeeping(void) {
#if FPV_TOUCH
    bool want=turned;
    if(want==turned_stored)return;
    nvs_handle_t store;
    if(nvs_open("fpv",NVS_READWRITE,&store)==ESP_OK) {
        (void)nvs_set_u8(store,"turned",want);(void)nvs_commit(store);nvs_close(store);
    }
    turned_stored=want; // one attempt per change, even if the store refuses
#endif
}
void fpv_lcd_signal(int db10,unsigned gain) {
    portENTER_CRITICAL(&guard);signal_db10=db10;signal_gain=gain;signal_at=esp_timer_get_time();portEXIT_CRITICAL(&guard);
}
void fpv_lcd_notice(const char *text) {
    portENTER_CRITICAL(&guard);snprintf(notice,sizeof(notice),"%.26s",text);notice_until=esp_timer_get_time()+3000000;portEXIT_CRITICAL(&guard);
}

void fpv_lcd_refresh(unsigned hz) {portENTER_CRITICAL(&guard);refresh_hz=hz;portEXIT_CRITICAL(&guard);}
void fpv_lcd_metrics(uint64_t *render_us,uint64_t *bytes) {
    portENTER_CRITICAL(&guard);*render_us=rendered_us;*bytes=transferred_bytes;portEXIT_CRITICAL(&guard);
}
/* Copies the picture store. Without `always` an unlocked or stale picture is
 * refused; with it the rows are copied as they stand and the result says
 * whether they are a locked, fresh picture. */
static bool copy_picture(fpv_snapshot_t *image,bool always) {
    int64_t now=esp_timer_get_time();
    portENTER_CRITICAL(&guard);
    bool pattern=test_pattern,valid=horizontal&&vertical&&now-last_line<500000;
    image->mhz=frequency;image->norm=pattern?2:standard;
    portEXIT_CRITICAL(&guard);
    if(!pattern&&!valid&&!always)return false;
    image->height=image->norm==2?240:288;image->synthetic=pattern;image->timestamp=now;
    for(unsigned r=0;r<image->height;r++) {
        uint8_t *dst=image->pixels+r*FPV_WIDTH;
        if(pattern) {
            for(unsigned x=0;x<FPV_WIDTH;x++)dst[x]=(uint8_t)((x/16)*36);
            image->ages[r]=0;image->flags[r]=0x80;
        } else {
            portENTER_CRITICAL(&guard);
            memcpy(dst,gray+r*FPV_WIDTH,FPV_WIDTH);
            uint32_t stamp=row_ms[r];image->flags[r]=row_flags[r];
            portEXIT_CRITICAL(&guard);
            uint32_t current=(uint32_t)(esp_timer_get_time()/1000),age=current-stamp;
            image->ages[r]=!stamp||age>=65535?65535:(uint16_t)age;
            for(unsigned x=0;x<FPV_WIDTH;x++)dst[x]=fpv_luma(dst[x]);
        }
    }
    return pattern||valid;
}
bool fpv_lcd_snapshot(fpv_snapshot_t *image) {return copy_picture(image,false);}
bool fpv_lcd_grab(fpv_snapshot_t *image) {return copy_picture(image,true);}
