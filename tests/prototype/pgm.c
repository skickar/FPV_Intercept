/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <string.h>
#include "fpv_pgm.h"
int main(void) {
    char out[4097];uint16_t ages[288];uint8_t flags[288];
    for(unsigned i=0;i<288;i++) {ages[i]=65535;flags[i]=(uint8_t)i;}
    for(unsigned height=240;height<=288;height+=48) {
        memset(out,0x55,sizeof(out));
        size_t n=fpv_pgm_header(out,4096,height,5880,2,0,123456789,0x1234abcd,ages,flags);
        assert(n>0&&n<4096&&out[n]==0&&out[4096]==0x55);
        assert(!strncmp(out,"P5\n# FPV_Intercept v1",20));
        assert(strstr(out,"crc32=1234abcd\n# age_ms 65535"));
        char end[32];snprintf(end,sizeof(end),"\n128 %u\n255\n",height);
        assert(!strcmp(out+n-strlen(end),end));
        assert(fpv_pgm_header(out,n,height,5880,2,0,123456789,0x1234abcd,ages,flags)==0);
        assert(fpv_pgm_header(out,n+1,height,5880,2,0,123456789,0x1234abcd,ages,flags)==n);
    }
    assert(!fpv_pgm_header(out,0,240,0,0,0,0,0,ages,flags));
    assert(!fpv_pgm_header(out,sizeof(out),241,0,0,0,0,0,ages,flags));
    puts("PASS PGM header bounds, metadata and PAL/NTSC dimensions");
}
