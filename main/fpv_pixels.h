/* SPDX-License-Identifier: GPL-3.0-or-later
 * Pure helpers shared with host tests. One displayed field, bob deinterlacing.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
static inline int fpv_row(unsigned line, unsigned flags) {
    if (!(flags & 8) || (flags & 4)) return -1;
    bool ntsc = (flags & 32) != 0;
    int first = ntsc ? ((flags & 2) ? 285 : 22) : ((flags & 2) ? 336 : 23);
    int row = (int)line - first;
    int height = ntsc ? 240 : 288;
    return row >= 0 && row < height ? row : -1;
}
static inline uint8_t fpv_luma(uint8_t sample) {
    int value = ((int)sample - 64) * 255 / 149;
    return value < 0 ? 0 : value > 255 ? 255 : (uint8_t)value;
}
