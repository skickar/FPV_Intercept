/* SPDX-License-Identifier: GPL-3.0-only
 * Measurements of the received signal, for testing a video source against
 * this receiver: carrier presence and bursts, sync pulse widths and timing,
 * the range of the instantaneous frequency, field structure and picture
 * levels. Pure integer helpers shared with the host tests; include
 * demod_dsp.h first. The receiver calls none of this unless a report was
 * asked for (SIG, MON), so normal reception costs nothing extra.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {FPV_EVT_RF_ON=1,FPV_EVT_RF_OFF=2,FPV_EVT_HLOCK=4,FPV_EVT_VLOCK=8,FPV_EVT_UNLOCK=16,FPV_EVT_VREJECT=32,FPV_EVT_VRESYNC=64};
enum {
    FPV_PROBE_TAPS=32,   /* samples looked at in every block for carrier presence */
    FPV_PROBE_ON=294,    /* sum of |I|+|Q| over the taps of a carrier at about -40 dBFS */
    FPV_PROBE_OFF=208,   /* about -43 dBFS: a present carrier has to fall this far */
    FPV_PROBE_EVERY=16,  /* one block in this many gets the pulse and frequency pass */
    FPV_PROBE_RAIL=508   /* |I| or |Q| at or above this counts as clipped */
};

typedef struct {
    /* running state, kept across reports */
    bool primed,on,hlock,vlock,vs_bad;
    int64_t edge_us,lock_us;
    uint32_t last_on_ms,last_off_ms,last_held_ms,vs_seen;
    unsigned vs_off,turn;
    /* gathered since the last report */
    struct {
        int64_t since_us;
        uint32_t blocks,present,bursts,taps,clipped,amp_peak;
        uint32_t sync0,fly0,acq0,relock0;
        uint32_t fields,vs_first,vs_second,vs_reject,vs_resync;
        uint32_t px_n,px_sum,px_over,px_under,px_hist[64];
        uint32_t passes,hist_n,hist[128];
        uint32_t n_hs,n_eq,n_broad,n_odd,per_n;
        uint64_t hs_width,per_sq;
        int64_t per_sum;
    } i;
} fpv_probe_t;

/* Sum of |I|+|Q| over the taps of one block, and how many taps sat on a rail. */
static inline uint32_t fpv_probe_carrier(const uint32_t *words,unsigned n,uint32_t *clipped) {
    uint32_t sum=0,clip=0;
    unsigned step=n/FPV_PROBE_TAPS;
    if(!step)step=1;
    for(unsigned j=0,k=0;j<n&&k<FPV_PROBE_TAPS;j+=step,k++) {
        int32_t i=((int32_t)(words[j]<<22))>>22,q=((int32_t)(words[j]<<12))>>22;
        uint32_t ai=(uint32_t)(i<0?-i:i),aq=(uint32_t)(q<0?-q:q);
        sum+=ai+aq;clip+=ai>=FPV_PROBE_RAIL||aq>=FPV_PROBE_RAIL;
    }
    if(clipped)*clipped=clip;
    return sum;
}
/* That sum as tenths of dBFS for a constant-envelope carrier of amplitude A:
 * mean(|I|+|Q|) = 1.273 A, full scale A = 724, as in fpv_level.h. */
static inline int fpv_probe_db10(uint32_t sum) {
    if(!sum)return -990;
    int v=(int)((dm_db100((uint64_t)sum*sum)-dm_db100(870368004ull))/10);
    return v< -990?-990:v>0?0:v;
}
static inline void fpv_probe_clear(fpv_probe_t *p,const vf_t *s,int64_t now) {
    memset(&p->i,0,sizeof(p->i));
    p->i.since_us=now;
    p->i.sync0=s->l_sync;p->i.fly0=s->l_fly;p->i.acq0=s->acq;p->i.relock0=s->relocks;
}
static inline void fpv_probe_start(fpv_probe_t *p,const vf_t *s,int64_t now) {
    memset(p,0,sizeof(*p));
    p->vs_seen=s->vsyncs;p->vs_bad=s->vs_bad!=0;p->vs_off=s->vs_off;p->edge_us=p->lock_us=now;
    fpv_probe_clear(p,s,now);
}

/* Pulses below the decoder's own sync threshold, measured the way it does it
 * (z = pol * bins, smoothed [1 2 1], gaps of up to two bins merged) but with
 * both edges interpolated, so a width is good to a fraction of a 0.2 us bin.
 * Widths and spacings are kept in 1/256 bin. */
static inline void fpv_probe_pulse(fpv_probe_t *p,int32_t lead,int32_t trail,int32_t line8,int32_t *previous) {
    int32_t width=trail-lead;
    if(width>=17*256&&width<=30*256) {            /* 3.4 to 6 us: a line sync pulse */
        p->i.n_hs++;p->i.hs_width+=(uint32_t)width;
        if(*previous>=0) {
            int32_t d=lead-*previous-line8;
            if(d>-line8/50&&d<line8/50) {p->i.per_n++;p->i.per_sum+=d;p->i.per_sq+=(uint64_t)((int64_t)d*d);}
        }
        *previous=lead;
    } else if(width>=8*256&&width<17*256)p->i.n_eq++;      /* 1.6 to 3.4 us: equalising */
    else if(width>=100*256&&width<=160*256)p->i.n_broad++; /* 20 to 32 us: broad (vertical sync) */
    else if(width>=4*256)p->i.n_odd++;
}
static inline void fpv_probe_bins(fpv_probe_t *p,const vf_t *s,const int16_t *v,unsigned nb) {
    p->i.passes++;
    for(unsigned b=0;b<nb;b+=4) {
        int index=(v[b]+256)>>2;
        p->i.hist[index<0?0:index>127?127:index]++;
    }
    p->i.hist_n+=(nb+3)/4;
    if(!s->locked||nb<8)return;
    const int pol=s->pol;
    const int32_t t4=(s->tip16+s->blank16)/8,line8=s->T16>>8;
    int32_t zp=pol*(v[0]+2*v[1]+v[2]),lead=0,trail=0,previous=-1;
    int in=zp<t4?2:0;                                /* 2: began before the block, not measured */
    unsigned gap=0;
    for(unsigned b=2;b+1<nb;b++) {
        int32_t z=pol*(v[b-1]+2*v[b]+v[b+1]);
        if(z<t4) {
            if(!in) {
                int32_t den=zp-z;
                lead=((int32_t)b<<8)-128+(den>0?((zp-t4)<<8)/den:0);in=1;
            }
            gap=0;
        } else if(in) {
            if(!gap) {
                int32_t den=z-zp;
                trail=((int32_t)b<<8)-128+(den>0?((t4-zp)<<8)/den:0);
            }
            if(++gap>2) {
                if(in==1)fpv_probe_pulse(p,lead,trail,line8,&previous);
                in=0;
            }
        }
        zp=z;
    }
}

/* Once per capture block, after vf_block. fresh says whether the decoder ran
 * its discriminator on this block (it skips three in four while searching).
 * Returns FPV_EVT_ bits for what changed. */
static inline unsigned fpv_probe_block(fpv_probe_t *p,const uint32_t *words,unsigned n,const vf_t *s,bool fresh,
                                       const uint8_t *records,unsigned count,int64_t now) {
    unsigned events=0;
    uint32_t clip,sum=fpv_probe_carrier(words,n,&clip);
    bool on=p->on?sum>=FPV_PROBE_OFF:sum>=FPV_PROBE_ON;
    if(!p->primed) {
        p->primed=true;p->on=on;p->edge_us=now;
        if(on) {p->i.bursts++;events|=FPV_EVT_RF_ON;}
    } else if(on!=p->on) {
        uint32_t ms=(uint32_t)((now-p->edge_us)/1000);
        if(on) {p->last_off_ms=ms;p->i.bursts++;events|=FPV_EVT_RF_ON;}
        else {p->last_on_ms=ms;events|=FPV_EVT_RF_OFF;}
        p->on=on;p->edge_us=now;
    }
    p->i.blocks++;
    if(on) {p->i.present++;p->i.taps+=FPV_PROBE_TAPS;p->i.clipped+=clip;}
    if(sum>p->i.amp_peak)p->i.amp_peak=sum;

    bool h=s->locked!=0,v=s->vlocked!=0;
    if(h&&!p->hlock) {p->lock_us=now;events|=FPV_EVT_HLOCK;}
    if(!h&&p->hlock) {p->last_held_ms=(uint32_t)((now-p->lock_us)/1000);events|=FPV_EVT_UNLOCK;}
    if(v&&!p->vlock)events|=FPV_EVT_VLOCK;
    p->hlock=h;p->vlock=v;

    /* Vertical sync. The decoder takes a sync that agrees with its line count,
     * or one that disagrees by the same amount twice running (a resync). One
     * that disagrees once is passed over (a reject): a source whose fields
     * are not 312.5 or 262.5 lines long shows up as rejects with no fields. */
    if(s->vsyncs!=p->vs_seen) {
        unsigned lines=s->std==1?625:525,since=s->since_vs%lines;
        unsigned given=(s->lineno+2*lines-1-since)%lines+1;   /* the line number that sync set */
        if(given==(s->std==1?313u:266u))p->i.vs_second++;else p->i.vs_first++;
        p->i.fields+=s->vsyncs-p->vs_seen;
        if(p->vs_bad) {p->i.vs_resync++;events|=FPV_EVT_VRESYNC;}
        p->vs_seen=s->vsyncs;
    }
    if(s->vs_bad&&(!p->vs_bad||s->vs_off!=p->vs_off)) {p->i.vs_reject++;events|=FPV_EVT_VREJECT;}
    p->vs_bad=s->vs_bad!=0;p->vs_off=s->vs_off;

    for(unsigned r=0;r<count;r++) {                 /* picture levels: numbered picture lines only */
        const uint8_t *record=records+r*(VF_REC+s->px);
        if((record[2]&(VF_F_VLOCK|VF_F_VBI))!=VF_F_VLOCK)continue;
        for(unsigned x=2;x<s->px;x+=4) {
            uint8_t b=record[VF_REC+x];
            p->i.px_hist[b>>2]++;p->i.px_sum+=b;p->i.px_n++;
            p->i.px_over+=b>=250;p->i.px_under+=b<48;
        }
    }

    if(fresh&&++p->turn>=(s->locked?FPV_PROBE_EVERY:FPV_PROBE_EVERY/4)) {
        p->turn=0;fpv_probe_bins(p,s,s->bins,n/s->B);
    }
    return events;
}

static inline uint32_t fpv_probe_root(uint64_t value) {
    uint64_t root=0,bit=1ull<<62;
    while(bit>value)bit>>=2;
    while(bit) {
        if(value>=root+bit) {value-=root+bit;root=(root>>1)+bit;}
        else root>>=1;
        bit>>=2;
    }
    return (uint32_t)root;
}
/* Histogram bucket to true kHz from the receiver's own frequency. The device
 * counts phase the other way round, so its high buckets are low frequencies. */
static inline int fpv_probe_khz(int bucket) {return -((bucket*4-256+2)*625)/32;}
static inline int fpv_probe_ire(int byte) {return (byte-64)*100/149;}

/* One SIG line. rf_db10 is the receiver's smoothed level, passed through. */
static inline int fpv_probe_report(const fpv_probe_t *p,const vf_t *s,char *text,size_t size,int64_t now,
                                   unsigned mhz,unsigned gain,int rf_db10) {
    uint32_t dt=(uint32_t)((now-p->i.since_us)/1000);
    int o=snprintf(text,size,"SIG t_ms=%u dt_ms=%u mhz=%u gain=%u rf_db10=%d peak_db10=%d clip_pm=%u present_pm=%u bursts=%u on_ms=%u off_ms=%u",
        (unsigned)(now/1000),(unsigned)dt,mhz,gain,rf_db10,fpv_probe_db10(p->i.amp_peak),
        p->i.taps?(unsigned)((uint64_t)p->i.clipped*1000/p->i.taps):0,
        p->i.blocks?(unsigned)((uint64_t)p->i.present*1000/p->i.blocks):0,(unsigned)p->i.bursts,
        (unsigned)(p->on?(uint32_t)((now-p->edge_us)/1000):p->last_on_ms),
        (unsigned)(p->on?p->last_off_ms:(uint32_t)((now-p->edge_us)/1000)));
    uint32_t sync=s->l_sync-p->i.sync0,fly=s->l_fly-p->i.fly0;
    o+=snprintf(text+o,o<(int)size?size-(size_t)o:0," hlock=%d vlock=%d norm=%d pol=%c locks=%u losses=%u held_ms=%u sync_pm=%u",
        s->locked,s->vlocked,s->locked?s->std:0,!s->locked?'-':s->pol>0?'H':'L',
        (unsigned)(s->acq-p->i.acq0),(unsigned)(s->relocks-p->i.relock0),
        (unsigned)(s->locked?(uint32_t)((now-p->lock_us)/1000):p->last_held_ms),
        sync+fly?(unsigned)((uint64_t)sync*1000/(sync+fly)):0);
    if(s->locked) {
        int32_t nominal=VF_T16[s->std],limit=nominal/200;
        int32_t tip=(int32_t)(-(int64_t)s->pol*s->tip16*625/512),blank=(int32_t)(-(int64_t)s->pol*s->blank16*625/512);
        o+=snprintf(text+o,o<(int)size?size-(size_t)o:0," line_ns=%d line_ppm=%d line_clamp=%d tip_khz=%d blank_khz=%d depth_khz=%d",
            (int)((int64_t)s->T16*200/65536),(int)((int64_t)(s->T16-nominal)*1000000/nominal),
            s->T16>=nominal+limit-2||s->T16<=nominal-limit+2,(int)tip,(int)blank,(int)(blank>tip?blank-tip:tip-blank));
        unsigned jitter=0;
        if(p->i.per_n>1) {
            int64_t mean=p->i.per_sum/(int64_t)p->i.per_n;
            uint64_t square=p->i.per_sq/p->i.per_n,mean2=(uint64_t)(mean*mean);
            jitter=square>mean2?fpv_probe_root(square-mean2)*25/32:0;
        }
        o+=snprintf(text+o,o<(int)size?size-(size_t)o:0," hsync_ns=%u jitter_ns=%u hs=%u eq=%u broad=%u odd=%u",
            p->i.n_hs?(unsigned)(p->i.hs_width*25/32/p->i.n_hs):0,jitter,
            (unsigned)p->i.n_hs,(unsigned)p->i.n_eq,(unsigned)p->i.n_broad,(unsigned)p->i.n_odd);
    }
    if(p->i.hist_n) {
        uint32_t c1=p->i.hist_n/100,c50=p->i.hist_n/2,c99=p->i.hist_n-p->i.hist_n/100,sum=0,edge=0;
        int b1=-1,b50=-1,b99=-1;
        for(int k=0;k<128;k++) {
            sum+=p->i.hist[k];
            if(b1<0&&sum>c1)b1=k;
            if(b50<0&&sum>c50)b50=k;
            if(b99<0&&sum>=c99)b99=k;
            if(k<=6||k>=122)edge+=p->i.hist[k];
        }
        if(b99<0)b99=127;
        o+=snprintf(text+o,o<(int)size?size-(size_t)o:0," f_lo_khz=%d f_mid_khz=%d f_hi_khz=%d edge_pm=%u",
            fpv_probe_khz(b99),fpv_probe_khz(b50),fpv_probe_khz(b1),(unsigned)((uint64_t)edge*1000/p->i.hist_n));
    }
    if(s->locked)                                   /* prog_lines: lines in a field of a source that is not interlaced, else 0 */
        o+=snprintf(text+o,o<(int)size?size-(size_t)o:0," fields=%u vs_first=%u vs_second=%u vs_reject=%u vs_resync=%u prog_lines=%u",
            (unsigned)p->i.fields,(unsigned)p->i.vs_first,(unsigned)p->i.vs_second,(unsigned)p->i.vs_reject,(unsigned)p->i.vs_resync,s->vs_prog);
    if(p->i.px_n) {                                 /* darkest and brightest 1 %: one stray pixel does not count */
        uint32_t c1=p->i.px_n/100,c99=p->i.px_n-p->i.px_n/100,sum=0;
        int low=-1,high=-1;
        for(int k=0;k<64;k++) {
            sum+=p->i.px_hist[k];
            if(low<0&&sum>c1)low=k;
            if(high<0&&sum>=c99)high=k;
        }
        if(high<0)high=63;
        o+=snprintf(text+o,o<(int)size?size-(size_t)o:0," black_ire=%d white_ire=%d mean_ire=%d over_pm=%u under_pm=%u",
            fpv_probe_ire(low*4+2),fpv_probe_ire(high*4+2),fpv_probe_ire((int)(p->i.px_sum/p->i.px_n)),
            (unsigned)((uint64_t)p->i.px_over*1000/p->i.px_n),(unsigned)((uint64_t)p->i.px_under*1000/p->i.px_n));
    }
    o+=snprintf(text+o,o<(int)size?size-(size_t)o:0,"\n");
    return o;
}
