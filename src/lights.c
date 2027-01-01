// SPDX-License-Identifier: GPL-2.0-or-later
// White light under the keys, the coloured side strip, the charging light and Caps Lock.
// The strip is one RGB lamp, so the effects of Vial's Underglow list run in time.
#include "quantum.h"
#include "chip.h"
#include "settings.h"
#include "flow.h"

enum { NONE, SOLID, BREATH=2, MOOD=6, SWIRL=9, SNAKE=15, KNIGHT=21, XMAS=24, GRADIENT=25, TEST=35, ALTERNATING=36 };

enum { AIR_MS=600000 };                 // without the USB dark after ten minutes, as in Keychron's firmware

uint8_t lights_signal;
static bool lit, low;
static uint16_t phase, shown, refused;
static uint32_t unused, effect_time;

// --- outputs --------------------------------------------------------------------

static void pwm_on(void) {              // 0x16874 and 0x16934
    GPIO(0x08)&=0xffffc0c0u;
    GPIO(0x0c)&=~0x3f0000u;
    for (unsigned i=0; i<6; ++i) PWM(8+8*i)=0xff;
    PWM(0)=(PWM(0)&0xff000000u)|0x111111u;
    CLOCKS|=2;
    CLOCKS&=~0x7000u;
    CLOCKS|=0x3000;
    CLOCKS&=~0x555u;
    IRQ_ENABLE&=~0x201fu;
    IRQ_PENDING=0x201f;
}
static void pwm_off(void) {             // 0x16838 and 0x168f8, the pins are driven low
    PWM(0)&=0xff000000u;
    GPIO(0x0c)&=~0x3fu;
    GPIO(0x08)|=0x3f;
    GPIO(0x08)&=0xc0c0c0ffu;
    GPIO(0x0c)&=~0x3f0000u;
    CLOCKS|=0x555;
}
static void caps_light(bool on) {       // 0x1ab14, active low
    if (on) GPIO(0x14)&=~1u;
    else GPIO(0x14)|=1;
}
void lights_start(void) {
    GPIO(0x10)|=1;                      // 0x1a3b4: Caps Lock and an unused lamp are plain outputs
    GPIO(0x10)&=0xfefefeffu;
    GPIO(0x14)&=~0x10000u;
    GPIO(0x18)|=1;
    GPIO(0x18)&=0xfefefeffu;
    GPIO(0x1c)&=~0x10000u;
    GPIO(0x1c)|=1;
    caps_light(false);
    pwm_off();
}
void lights_off(void) {
    caps_light(false);
    if (lit) pwm_off();
    lit=false;
}

bool lights_dark(void) { return !lit; }
void lights_skip(unsigned ms) { unused+=ms; }
void lights_battery(void) { shown=2000; }
void lights_refuse(void) { refused=800; }

// --- effects of the strip ----------------------------------------------------------

static uint8_t scale(unsigned a, unsigned b) { return (a*b+255)>>8; }
static void convert(uint8_t bgr[3], uint8_t hue, uint8_t s, uint8_t v) {
    unsigned h=hue*6u, f=h&255;
    uint8_t p=scale(v,255-s), q=scale(v,255-scale(s,f)), t=scale(v,255-scale(s,255-f)), r, g, b;
    switch (h>>8) {
        case 0: r=v; g=t; b=p; break;
        case 1: r=q; g=v; b=p; break;
        case 2: r=p; g=v; b=t; break;
        case 3: r=p; g=q; b=v; break;
        case 4: r=t; g=p; b=v; break;
        default: r=v; g=p; b=q; break;
    }
    bgr[0]=b; bgr[1]=g; bgr[2]=r;
}
// Position 0..255 inside a period, and the same going up and down.
static uint8_t turn(unsigned time, unsigned period) { return (time%period)*256u/period; }
static uint8_t swing(uint8_t at) { return at<128 ? at*2 : 511-at*2; }

static void strip(uint8_t bgr[3]) {
    static const uint16_t breath[4]={7680,5120,2560,1280}, mood[3]={30720,15360,7680},
                          swirl[3]={12800,6400,2560}, flash[3]={2000,1000,500};
    static const uint8_t range[5]={255,127,85,64,32};
    const Preferences *p=preferences();
    unsigned time=effect_time/160, n=p->effect;
    uint8_t h=p->hue, s=p->saturation, v=p->value;
    uint8_t vivid=s ? s : 255;          // effects that change the hue need a color
    if (n==NONE) v=0;
    else if (n>=ALTERNATING) { h+=time/1000&1 ? 128 : 0; s=vivid; }
    else if (n==TEST) { h=time/1000%3*85; s=255; }
    else if (n>=GRADIENT) {             // drifts over the range of the gradient and back
        uint8_t shift=scale(swing(turn(time,10000)),range[(n-GRADIENT)/2]);
        h+=(n-GRADIENT)&1 ? -shift : shift;
        s=vivid;
    } else if (n==XMAS) { h=time/1000&1 ? 85 : 0; s=255; }
    else if (n>=KNIGHT) v=scale(v,255-turn(time,flash[n-KNIGHT]));
    else if (n>=SNAKE) v=turn(time,flash[(n-SNAKE)/2])<128 ? v : 0;
    else if (n>=SWIRL) {
        uint8_t at=turn(time,swirl[(n-SWIRL)/2]);
        h=(n-SWIRL)&1 ? -at : at;
        s=vivid;
    } else if (n>=MOOD) { h=turn(time,mood[n-MOOD]); s=vivid; }
    else if (n>=BREATH) {
        uint8_t level=swing(turn(time,breath[n-BREATH]));
        v=scale(v,scale(level,level));  // even to the eye
    }
    convert(bgr,h,s,v);
}

void lights_update(bool active, bool pressed, bool tick) {
    const Preferences *p=preferences();
    if (tick) {
        power_tick();
        phase=(phase+1)&4095;
        effect_time+=32+p->speed;       // speed 128 is one step per millisecond
        if (unused<AIR_MS) ++unused;
        if (shown) --shown;
        if (refused) --refused;
    }
    if (pressed || !active) unused=0;
    if (usb_suspended() && !refused) { lights_off(); return; }
    unsigned percent=power_percent();
    if (percent<=10) low=true;
    else if (percent>=15) low=false;
    bool dark=!active || (!power_cable() && (low || (air && unused>=AIR_MS))) || (p->timeout && unused>=1000u*p->timeout);
    uint8_t duty[6]={0};                // white, blue, green, red, charging
    if (!dark) {
        unsigned wave=phase&2047;
        duty[0]=p->breathing ? p->brightness*(wave<=1024 ? wave : 2048-wave)>>10 : p->brightness;
        if (!air || p->strip) strip(duty+1);
    }
    // Nearly empty: the lights stay off, and every key shows a red strip instead.
    if (low && active && !power_cable() && unused<1500) duty[3]=64;
    if (shown && active) {              // green, yellow from 50%, red from 20%
        duty[1]=0;
        duty[2]=percent>50 ? 255 : percent>20 ? 110 : 0;
        duty[3]=percent>50 ? 0 : 255;
    }
    // The front lamp: breathes while charging, and steady when full if that is wanted.
    if (power_cable() && p->lamp!=LAMP_OFF) {
        if (!power_full()) duty[4]=(phase<2048 ? phase : 4095-phase)>>3;
        else if (p->lamp==LAMP_CABLE) duty[4]=255;
    }
    if (lights_signal) {
        duty[0]=duty[1]=lights_signal==2 ? 160 : 0;
        duty[2]=duty[3]=0;
    }
    if (refused) {
        memset(duty,0,sizeof duty);
        duty[3]=refused/200&1 ? 255 : 0;
    }
    bool any=duty[0]|duty[1]|duty[2]|duty[3]|duty[4];
    if (any!=lit) any ? pwm_on() : pwm_off();   // its clock costs current in the dark too
    lit=any;
    for (unsigned i=0; any && i<6; ++i) PWM(8+8*i)=(uint32_t)duty[i]<<16|0xff;
    caps_light(active && leds&2);
}

// --- keys ----------------------------------------------------------------------------

void lights_effect(uint8_t effect) {
    Preferences *p=preferences();
    if (effect>ALTERNATING) return;
    p->effect=effect;
    if (effect) p->last_effect=effect;
    effect_time=0;
}
// Next of eight clearly different colors, white included.
static void color(Preferences *p, int step) {
    static const uint8_t hue[7]={0,21,43,85,128,170,213};
    unsigned n=7;
    if (p->saturation)
        for (n=0; n<6 && hue[n+1]<=p->hue; ++n) {}
    n=(n+step)&7;
    p->hue=n==7 ? 0 : hue[n];
    p->saturation=n==7 ? 0 : 255;
    if (!p->value) p->value=255;
    // The key must have a visible result: leave effects that ignore the color.
    uint8_t e=p->effect;
    if (!e || (e>=MOOD && e<SNAKE) || e==XMAS || e==TEST) lights_effect(SOLID);
}
static void more(uint8_t *v) { *v=*v>223 ? 255 : *v+32; }
static void less(uint8_t *v) { *v=*v<32 ? 0 : *v-32; }

bool lights_key(uint16_t code) {
    static const uint8_t steps[5]={0,0x1e,0x5a,0x96,0xd2};      // brightness of the stock, 0x2296f
    static const uint8_t ring[4]={SOLID,BREATH+1,MOOD+1,NONE};
    static const uint8_t plain[]={SOLID,BREATH+1,MOOD+1,SWIRL+2,SNAKE+2,KNIGHT+1,XMAS,GRADIENT,TEST};
    Preferences *p=preferences();
    unsigned n=0;
    // Without the USB the strip stays dark until one of its keys is pressed, and the step to "none" ends that.
    if (air && code>=QK_UNDERGLOW_TOGGLE) {
        bool last=code==QK_UNDERGLOW_TOGGLE || (code==QK_UNDERGLOW_MODE_NEXT && p->effect==ring[2]) ||
                  (code==QK_UNDERGLOW_MODE_PREVIOUS && p->effect==ring[0]);
        bool was=p->strip;
        p->strip=!was || !last;
        if (!was || last) {
            if (!p->effect || last) lights_effect(SOLID);
            profile_changed();
            return true;
        }
    }
    switch (code) {
        case QK_BACKLIGHT_ON: if (p->brightness) break; // fall through
        case QK_BACKLIGHT_TOGGLE: p->brightness=p->brightness ? 0 : steps[2]; break;
        case QK_BACKLIGHT_OFF: p->brightness=0; break;
        case QK_BACKLIGHT_UP:
        case QK_BACKLIGHT_STEP:
            while (n<sizeof steps && steps[n]<=p->brightness) ++n;
            if (n<sizeof steps) p->brightness=steps[n];
            else if (code==QK_BACKLIGHT_STEP) p->brightness=0;
            break;
        case QK_BACKLIGHT_DOWN:
            for (n=sizeof steps-1; n && steps[n]>=p->brightness; --n) {}
            p->brightness=steps[n];
            break;
        case QK_BACKLIGHT_TOGGLE_BREATHING: p->breathing^=1; break;
        case QK_UNDERGLOW_TOGGLE: lights_effect(p->effect ? NONE : p->last_effect ? p->last_effect : SOLID); break;
        case QK_UNDERGLOW_MODE_NEXT:
        case QK_UNDERGLOW_MODE_PREVIOUS:
            while (n<3 && ring[n]!=p->effect) ++n;
            if (n==3 && p->effect) n=code==QK_UNDERGLOW_MODE_NEXT ? 3 : 1;      // any other: to solid
            lights_effect(ring[(n+(code==QK_UNDERGLOW_MODE_NEXT ? 1 : 3))&3]);
            break;
        case QK_UNDERGLOW_HUE_UP: color(p,1); break;
        case QK_UNDERGLOW_HUE_DOWN: color(p,-1); break;
        case QK_UNDERGLOW_SATURATION_UP: more(&p->saturation); break;
        case QK_UNDERGLOW_SATURATION_DOWN: less(&p->saturation); break;
        case QK_UNDERGLOW_VALUE_UP: more(&p->value); break;
        case QK_UNDERGLOW_VALUE_DOWN: less(&p->value); break;
        case QK_UNDERGLOW_SPEED_UP: more(&p->speed); break;
        case QK_UNDERGLOW_SPEED_DOWN: less(&p->speed); break;
        case RGB_MODE_PLAIN ... RGB_MODE_RGBTEST: lights_effect(plain[code-RGB_MODE_PLAIN]); break;
        default: return false;
    }
    profile_changed();
    return true;
}
