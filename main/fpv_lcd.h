/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define FPV_WIDTH 128
#define FPV_ROWS 288
esp_err_t fpv_lcd_init(void);
void fpv_lcd_lines(const uint8_t *records, unsigned count, unsigned width);
void fpv_lcd_status(unsigned mhz, unsigned norm, bool hlock, bool vlock, bool scanning);
void fpv_lcd_clear(void);
void fpv_lcd_test(bool enabled);
uint32_t fpv_lcd_frames(void);
uint32_t fpv_lcd_line_count(void);
int fpv_lcd_button(void);

void fpv_lcd_refresh(unsigned hz);
void fpv_lcd_metrics(uint64_t *render_us,uint64_t *bytes);
