/* SPDX-License-Identifier: GPL-3.0-only
 * The SIG measurements, checked against a synthetic FM video signal whose
 * timing and levels are known: interlaced PAL or NTSC per ITU-R BT.470 with
 * equalising and broad pulses, the same composite model as tests/espsoup.
 *
 *     probe [dump-file]
 *
 * With a file name it also writes what the SCOPE command sends for 64 blocks
 * of the PAL signal, for the host tool's own checks. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "families/c5_c6_c61/demod_dsp.h"
#include "fpv_probe.h"

typedef struct {double line,active0,active; int lines; bool ntsc;} norm_t;
static const norm_t PAL={64e-6,10.5e-6,52e-6,625,false};
static const norm_t NTSC={1/15734.264,9.4e-6,52.6e-6,525,true};

/* Half-line pulse pattern of a line: B broad, E equalising, S sync, - nothing. */
static const char *halves(const norm_t *n,int line) {
    if(!n->ntsc) {
        if(line<=2||line==314||line==315)return "BB";
        if(line==3)return "BE";
        if(line==313)return "EB";
        if(line==4||line==5||line==311||line==312||line==316||line==317||line==624||line==625)return "EE";
        if(line==318)return "E-";
        if(line==623)return "SE";
        return "S-";
    }
    if(line<=3||(line>=7&&line<=9)||line==264||line==265||line==270||line==271)return "EE";
    if((line>=4&&line<=6)||line==267||line==268)return "BB";
    if(line==266)return "EB";
    if(line==269)return "BE";
    if(line==272)return "E-";
    if(line==263)return "SE";
    return "S-";
}
static bool picture_line(const norm_t *n,int line) {
    if(!n->ntsc)return (line>=23&&line<=310)||(line>=336&&line<=623);
    return (line>=22&&line<=261)||(line>=285&&line<=524);
}
/* Composite level at time t: -0.3 sync tip, 0 blanking, 0.7 white. The
 * picture is eight grey bars, white on the left. */
static double composite(const norm_t *n,double t,double sync_width) {
    double frame=n->lines*n->line;
    t=fmod(t,frame);if(t<0)t+=frame;
    int index=(int)(t/n->line),line=index+1;
    double in_line=t-index*n->line,half=n->line/2;
    const char *pattern=halves(n,line);
    int h=in_line<half?0:1;
    double in_half=in_line-h*half;
    char c=pattern[h];
    if(c=='B')return in_half<half-4.7e-6?-0.3:0;
    if(c=='E')return in_half<2.35e-6?-0.3:0;
    if(c=='-'&&pattern[0]!='S')return 0;
    if(in_line<sync_width)return -0.3;
    if(!picture_line(n,line)||in_line<n->active0||in_line>=n->active0+n->active)return 0;
    int bar=(int)((in_line-n->active0)/n->active*8);
    return 0.7*(7-(bar>7?7:bar))/7;
}

typedef struct {
    const norm_t *norm;
    double sync_width,carrier,volt,amplitude,mean,phase;
    uint64_t sample;
} source_t;
/* One block of device words: the composite, smoothed over three samples,
 * moves the frequency by `volt` Hz per unit around the carrier offset. */
static void emit(source_t *s,uint32_t *words,unsigned n) {
    for(unsigned j=0;j<n;j++,s->sample++) {
        double t=(double)s->sample/20e6,v=0;
        for(int k=-1;k<=1;k++)v+=composite(s->norm,t+k/20e6,s->sync_width);
        v/=3;
        s->phase+=2*M_PI*(s->carrier+s->volt*(v-s->mean))/20e6;
        int i=(int)lround(s->amplitude*cos(s->phase)),q=(int)lround(-s->amplitude*sin(s->phase));   /* device Q is turned */
        i=i>511?511:i< -512?-512:i;q=q>511?511:q< -512?-512:q;
        words[j]=((uint32_t)i&1023)|(((uint32_t)q&1023)<<10)|0x5a500000u;
    }
}
static int field(const char *line,const char *key) {
    char pattern[40];snprintf(pattern,sizeof(pattern)," %s=",key);
    const char *at=strstr(line,pattern);
    assert(at&&"field missing from the SIG line");
    return atoi(at+strlen(pattern));
}
static void near(const char *line,const char *key,int want,int tolerance) {
    int got=field(line,key);
    if(got<want-tolerance||got>want+tolerance) {
        fprintf(stderr,"%s=%d, expected %d +/- %d\n%s",key,got,want,tolerance,line);
        abort();
    }
}

enum {WORDS=8192,GAP=3072,LINES=24};
static uint32_t words[WORDS];
static int16_t bins[WORDS/4+4];
static vf_run_t runs[384];
static uint8_t records[LINES*(8+128)];

static void run(const norm_t *norm,double sync_width,double volt,double amplitude,char *line,size_t size,const char *dump) {
    source_t source={.norm=norm,.sync_width=sync_width,.carrier=2e6,.volt=volt,.amplitude=amplitude,.mean=0.2};
    vf_t video={.fin=20000000,.D=2,.px=128,.sel=1};
    assert(vf_init(&video));
    video.tab=vf_atan_tab;video.bins=bins;video.runs=runs;video.maxruns=384;
    fpv_probe_t probe;
    int64_t now=0;
    fpv_probe_start(&probe,&video,now);
    FILE *out=dump?fopen(dump,"wb"):NULL;
    unsigned events=0,kept=0;
    for(unsigned block=0;block<3200;block++) {      /* 1.8 s of signal */
        emit(&source,words,WORDS);
        unsigned count=vf_block(&video,words,WORDS,block?GAP:0,now,records,LINES);
        events|=fpv_probe_block(&probe,words,WORDS,&video,true,records,count,now);
        if(block==1600)fpv_probe_clear(&probe,&video,now);   /* report the second half only */
        if(out&&block>=1600&&kept<64) {
            if(!kept) {
                fprintf(out,"SCOPE 64 %u %u 5800 50 %u %d %d %d %d %d %d %d %lld %u %u 00000000\n",WORDS,WORDS/4,video.qs,
                    video.locked,video.vlocked,video.std,video.pol,(int)video.tip16,(int)video.blank16,(int)video.T16,
                    (long long)(video.pred-video.blk0),video.lineno,64*(4+WORDS/2));
            }
            uint32_t gap=GAP;
            fwrite(&gap,4,1,out);fwrite(bins,2,WORDS/4,out);kept++;
        }
        source.sample+=GAP;now+=(WORDS+GAP)/20;
    }
    if(out)fclose(out);
    assert(video.locked&&video.vlocked);
    assert((events&(FPV_EVT_RF_ON|FPV_EVT_HLOCK|FPV_EVT_VLOCK))==(FPV_EVT_RF_ON|FPV_EVT_HLOCK|FPV_EVT_VLOCK));
    assert(!(events&(FPV_EVT_RF_OFF|FPV_EVT_UNLOCK)));
    int n=fpv_probe_report(&probe,&video,line,size,now,5800,50,-100);
    assert(n>0&&(size_t)n<size&&line[n-1]=='\n');
}

int main(int argc,char **argv) {
    char line[900];

    /* Carrier 2 MHz above the receiver, 4 MHz per unit of video, mean level
     * 0.2: tip at 2000 + 4000 * (-0.3 - 0.2) = 0 kHz, blanking at 1200 kHz,
     * white at 4000 kHz. Amplitude 300 is -7.7 dBFS. */
    run(&PAL,4.7e-6,4e6,300,line,sizeof(line),argc>1?argv[1]:NULL);
    fputs(line,stdout);
    assert(strstr(line," hlock=1 vlock=1 norm=1 pol=L "));
    near(line,"peak_db10",-77,12);
    near(line,"present_pm",1000,0);
    near(line,"clip_pm",0,0);
    near(line,"sync_pm",1000,40);
    near(line,"line_ns",64000,8);
    near(line,"line_clamp",0,0);
    near(line,"tip_khz",0,60);
    near(line,"blank_khz",1200,60);
    near(line,"depth_khz",1200,60);
    near(line,"hsync_ns",4700,120);
    near(line,"jitter_ns",0,40);
    near(line,"f_lo_khz",0,160);
    near(line,"f_hi_khz",4000,160);
    near(line,"edge_pm",0,0);
    assert(field(line,"fields")>=30&&field(line,"vs_first")>=10&&field(line,"vs_second")>=10);
    near(line,"vs_reject",0,0);
    near(line,"vs_resync",0,0);
    assert(field(line,"hs")>300&&field(line,"eq")>0&&field(line,"broad")>0);
    near(line,"black_ire",0,4);
    near(line,"white_ire",100,4);
    near(line,"over_pm",0,0);
    near(line,"under_pm",0,0);

    /* A source with 6 us sync pulses and half the deviation must read so. */
    run(&PAL,5.8e-6,2e6,300,line,sizeof(line),NULL);
    near(line,"hsync_ns",5800,120);
    near(line,"depth_khz",600,40);
    near(line,"line_ns",64000,8);

    /* NTSC, and a carrier driven into the converter's rails. */
    run(&NTSC,4.7e-6,4e6,700,line,sizeof(line),NULL);
    fputs(line,stdout);
    assert(strstr(line," hlock=1 vlock=1 norm=2 pol=L "));
    near(line,"line_ns",63556,8);
    assert(field(line,"fields")>=30&&field(line,"vs_first")>=10&&field(line,"vs_second")>=10);
    assert(field(line,"clip_pm")>100);

    /* Too much deviation for the 10 MHz the discriminator can tell apart:
     * white at 2000 + 9000 * 0.5 = 6500 kHz folds over, and the report shows
     * frequencies at the edge of the range. */
    run(&PAL,4.7e-6,9e6,300,line,sizeof(line),NULL);
    fputs(line,stdout);
    assert(field(line,"edge_pm")>20);

    assert(fpv_probe_root(0)==0&&fpv_probe_root(1)==1&&fpv_probe_root(1000000)==1000&&fpv_probe_root(999999)==999);
    assert(fpv_probe_db10(0)==-990&&abs(fpv_probe_db10(29502))<=1&&abs(fpv_probe_db10(2950)+200)<=1);
    assert(fpv_probe_khz(64)==-39&&fpv_probe_khz(0)==4960&&fpv_probe_ire(64)==0&&fpv_probe_ire(213)==100);
    puts("PASS signal probe: timing, levels, fields, clipping and range");
    return 0;
}
