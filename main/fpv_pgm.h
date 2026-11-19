/* SPDX-License-Identifier: GPL-3.0-only
 * Bounded portable PGM header, including row age and source-line flags.
 * Pixel bytes follow immediately; crc32 covers those bytes only. */
#pragma once
#include <stdio.h>
#include <stdint.h>
#include <stdarg.h>
static int fpv_append(char *out,size_t cap,size_t *used,const char *fmt,...) {
    if(*used>=cap)return 0;
    va_list ap;va_start(ap,fmt);
    int n=vsnprintf(out+*used,cap-*used,fmt,ap);va_end(ap);
    if(n<0||(size_t)n>=cap-*used)return 0;
    *used+=(size_t)n;return 1;
}
static size_t fpv_pgm_header(char *out,size_t cap,unsigned height,unsigned mhz,
                           unsigned norm,int synthetic,int64_t timestamp,uint32_t crc,
                           const uint16_t *ages,const uint8_t *flags) {
    if(height!=240&&height!=288)return 0;
    size_t n=0;
    if(!fpv_append(out,cap,&n,"P5\n# FPV_Intercept v1 mhz=%u norm=%u synthetic=%d t_us=%lld crc32=%08lx\n# age_ms",mhz,norm,synthetic,(long long)timestamp,(unsigned long)crc))return 0;
    for(unsigned y=0;y<height;y++)if(!fpv_append(out,cap,&n," %u",ages[y]))return 0;
    if(!fpv_append(out,cap,&n,"\n# flags_hex "))return 0;
    for(unsigned y=0;y<height;y++)if(!fpv_append(out,cap,&n,"%02x",flags[y]))return 0;
    if(!fpv_append(out,cap,&n,"\n128 %u\n255\n",height))return 0;
    return n;
}
