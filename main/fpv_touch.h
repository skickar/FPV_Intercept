/* SPDX-License-Identifier: GPL-3.0-only
 * Pure CST3530 helpers shared with host tests. The report layout (nine bytes
 * read from 0xD0070000) follows Waveshare's esp_lcd_touch_cst3530.c at
 * 0196dcb7 (Apache-2.0, see THIRD_PARTY-waveshare-LICENSE). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {FPV_ZONE_NONE,FPV_ZONE_LEFT,FPV_ZONE_MIDDLE,FPV_ZONE_RIGHT};

/* First contact of a report, in the glass's own 240 x 320 portrait frame.
 * Byte 3 low nibble counts contacts; byte 8 high nibble is 0 once lifted. */
static inline bool fpv_touch_point(const uint8_t report[9],uint16_t *x,uint16_t *y) {
    unsigned count=report[3]&0x0f;
    if(!count||count>5||!(report[8]&0xf0))return false;
    *x=(uint16_t)(((report[7]&0x0f)<<8)|report[4]);
    *y=(uint16_t)(((report[7]&0xf0)<<4)|report[5]);
    return *x<240&&*y<320;
}

/* The landscape picture's horizontal axis is the glass's long axis. With the
 * default MADCTL it runs with portrait y; turned 180 degrees it runs against
 * it. Thirds: left, middle, right. */
static inline unsigned fpv_touch_zone(uint16_t portrait_y,bool turned) {
    unsigned x=turned?319u-portrait_y:portrait_y;
    return x<107?FPV_ZONE_LEFT:x<213?FPV_ZONE_MIDDLE:FPV_ZONE_RIGHT;
}

/* Active-low key bits for fpv_keys_poll: bit 0 left, bit 1 right, bit 2 BOOT. */
static inline unsigned fpv_touch_keys(unsigned zone,unsigned boot_level) {
    return (zone!=FPV_ZONE_LEFT)|((zone!=FPV_ZONE_RIGHT)<<1)|((boot_level&1)<<2);
}
