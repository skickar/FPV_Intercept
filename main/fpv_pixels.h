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

/* Exact nearest-neighbour 128 -> 320 RGB666 expansion. Each source pair is
 * replicated 3+2 times, removing division and text work from the pixel loop. */
static inline void fpv_expand_row(uint8_t *dst,const uint8_t *src,const uint8_t *lut) {
    for(unsigned pair=0;pair<64;pair++) {
        uint8_t a=lut[src[2*pair]],b=lut[src[2*pair+1]];
        for(unsigned j=0;j<9;j++)dst[j]=a;
        for(unsigned j=9;j<15;j++)dst[j]=b;
        dst+=15;
    }
}
