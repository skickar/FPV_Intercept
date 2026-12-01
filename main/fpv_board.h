/* SPDX-License-Identifier: GPL-3.0-only
 * Board selection. Numbers are ESP32-C5 GPIOs; EXIO masks are CH32V003 pins.
 * ESP32-C5-Touch-LCD-2.8 connections follow Waveshare's BSP header and
 * CH32V003 notes at 0196dcb7 (Apache-2.0, see THIRD_PARTY-waveshare-LICENSE). */
#pragma once
#include "sdkconfig.h"

#define FPV_PIN_SCLK 6
#define FPV_PIN_MOSI 7
#define FPV_PIN_BOOT 28

#if CONFIG_FPV_BOARD_TOUCH_LCD_2_8
#define FPV_BOARD_NAME "ESP32-C5-Touch-LCD-2.8"
#define FPV_TOUCH 1
#define FPV_PIN_SDA 0
#define FPV_PIN_SCL 1
#define FPV_PIN_MISO 8
#define FPV_PIN_LCD_DC 9
#define FPV_PIN_LCD_CS 10
#define FPV_PIN_SD_CS 23
#define FPV_PIN_TOUCH_INT 5
#define FPV_TOUCH_ADDRESS 0x58
/* EXIO0 touch reset, EXIO1 LCD reset, EXIO3 speaker amplifier enable. Only
 * these become outputs; the SHTC3 and header pins stay inputs. */
#define FPV_EXIO_OUTPUTS 0x0bu
#define FPV_EXIO_RESETS 0x03u
/* ST7789, 240 x 320 glass used as 320 x 240 landscape. */
#define FPV_SCREEN_ROWS 240
#define FPV_MADCTL 0x60
#define FPV_MADCTL_TURNED 0xa0
#else
#define FPV_BOARD_NAME "ESP32-C5-LCD-2.73"
#define FPV_TOUCH 0
#define FPV_PIN_SDA 27
#define FPV_PIN_SCL 26
#define FPV_PIN_MISO 5
#define FPV_PIN_LCD_DC 4
#define FPV_PIN_LCD_CS 8
#define FPV_PIN_SD_CS 9
#define FPV_PIN_LEFT 2
#define FPV_PIN_RIGHT 3
#define FPV_SCREEN_ROWS 320
#endif
