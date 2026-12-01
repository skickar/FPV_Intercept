/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define FPV_WIDTH 128
#define FPV_ROWS 288
typedef struct {
    uint8_t *pixels;
    uint16_t ages[FPV_ROWS];
    uint8_t flags[FPV_ROWS];
    unsigned height,mhz,norm;
    bool synthetic;
    int64_t timestamp;
} fpv_snapshot_t;
bool fpv_lcd_snapshot(fpv_snapshot_t *image);
/* Like fpv_lcd_snapshot but never refuses: the rows are copied as they stand
 * and the result says whether they are a locked, fresh picture. */
bool fpv_lcd_grab(fpv_snapshot_t *image);
esp_err_t fpv_lcd_init(void);
void fpv_lcd_lines(const uint8_t *records, unsigned count, unsigned width);
void fpv_lcd_status(unsigned mhz, unsigned norm, bool hlock, bool vlock, bool scanning);
void fpv_lcd_signal(int db10,unsigned gain);
void fpv_lcd_notice(const char *text);
void fpv_lcd_clear(void);
void fpv_lcd_test(bool enabled);
uint32_t fpv_lcd_frames(void);
uint32_t fpv_lcd_line_count(void);
int fpv_lcd_button(void);

void fpv_lcd_refresh(unsigned hz);
void fpv_lcd_metrics(uint64_t *render_us,uint64_t *bytes);
/* BOARD on every board; FLIP and BARS only where the screen can turn. */
bool fpv_lcd_command(const char *line,char *reply,size_t size);
/* Capture task only: stores a changed screen direction. Flash work stalls
 * capture for a few milliseconds, once per change. */
void fpv_lcd_housekeeping(void);
