/* SPDX-License-Identifier: GPL-3.0-only
 * Mean AC I/Q power from up to 1024 packed signed 10-bit samples. Full-scale
 * reference is 2*512^2; this is baseband dBFS, not calibrated antenna dBm. */
#pragma once
#include <stdint.h>
static inline uint32_t fpv_iq_ac_power(const uint32_t *words,unsigned n) {
    if(n>1024)n=1024;
    if(!n)return 0;
    int32_t si=0,sq=0;uint32_t power=0;
    for(unsigned j=0;j<n;j++) {
        int32_t i=((int32_t)(words[j]<<22))>>22;
        int32_t q=((int32_t)(words[j]<<12))>>22;
        si+=i;sq+=q;power+=(uint32_t)(i*i+q*q);
    }
    uint64_t variance=(uint64_t)power*n-(uint64_t)((int64_t)si*si)-(uint64_t)((int64_t)sq*sq);
    return (uint32_t)(variance/((uint64_t)n*n));
}
