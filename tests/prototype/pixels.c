#include <assert.h>
#include "fpv_pixels.h"
int main(void) {
    uint8_t source[128], expanded[960], lut[256];
    for(unsigned i=0;i<256;i++)lut[i]=fpv_luma(i)&0xfc;
    for(unsigned seed=0;seed<256;seed++) {
        for(unsigned i=0;i<128;i++)source[i]=(uint8_t)(i*37+seed);
        fpv_expand_row(expanded,source,lut);
        for(unsigned x=0;x<320;x++)for(unsigned c=0;c<3;c++)
            assert(expanded[x*3+c]==lut[source[x*128/320]]);
    }
    // Exact active picture boundaries for each field. VBI and unlocked
    // records must never index the PSRAM image.
    assert(fpv_row(23,8)==0); assert(fpv_row(310,8)==287);
    assert(fpv_row(336,8|2)==0); assert(fpv_row(623,8|2)==287);
    assert(fpv_row(22,8|32)==0); assert(fpv_row(261,8|32)==239);
    assert(fpv_row(285,8|32|2)==0); assert(fpv_row(524,8|32|2)==239);
    for (unsigned flags=0; flags<128; flags++) {
        for (unsigned line=0; line<1024; line++) {
            int r=fpv_row(line,flags);
            assert(r<((flags&32)?240:288));
            if (!(flags&8) || (flags&4)) assert(r==-1);
        }
    }
    assert(fpv_luma(0)==0); assert(fpv_luma(64)==0);
    assert(fpv_luma(213)==255); assert(fpv_luma(255)==255);
    for(unsigned i=1;i<256;i++) assert(fpv_luma(i)>=fpv_luma(i-1));
}
