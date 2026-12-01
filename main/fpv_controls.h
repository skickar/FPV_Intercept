/* SPDX-License-Identifier: GPL-3.0-only
 * Active-low keys: GPIO2/3/28 on the LCD-2.73, or touch left/right plus GPIO28
 * on the Touch-LCD-2.8. One action per gesture; held keys never repeat. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum {FPV_KEY_NONE,FPV_KEY_PREV,FPV_KEY_NEXT,FPV_KEY_SNAP,FPV_KEY_AUTO,FPV_KEY_SCAN};
typedef struct {
    unsigned raw,stable,active;
    uint32_t changed,pressed;
    bool fired,suppress;
} fpv_keys_t;
#define FPV_KEYS_INITIALIZER {.raw=7,.stable=7}
static inline int fpv_keys_poll(fpv_keys_t *s,unsigned raw,uint32_t now) {
    raw&=7;
    if(raw!=s->raw) {s->raw=raw;s->changed=now;}
    if(raw!=s->stable&&(uint32_t)(now-s->changed)>=30) {
        s->stable=raw;unsigned down=(~raw)&7;
        if(down&&(down&(down-1))) {s->suppress=true;s->active=0;}
        else if(s->suppress) {if(!down)s->suppress=false;s->active=0;}
        else if(!down&&s->active) {
            unsigned key=s->active;s->active=0;
            if(s->fired)return FPV_KEY_NONE;
            return key==1?FPV_KEY_PREV:key==2?FPV_KEY_NEXT:FPV_KEY_SNAP;
        } else if(down&&!s->active) {s->active=down;s->pressed=now;s->fired=false;}
        else if(down!=s->active) {s->suppress=true;s->active=0;}
    }
    if(!s->suppress&&s->active&&!s->fired&&raw==s->stable&&
       (uint32_t)(now-s->pressed)>=1200) {
        if(s->active==1||s->active==4) {
            s->fired=true;return s->active==1?FPV_KEY_SCAN:FPV_KEY_AUTO;
        }
    }
    return FPV_KEY_NONE;
}
