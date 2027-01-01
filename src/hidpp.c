// SPDX-License-Identifier: GPL-2.0-or-later
// HID++ 2.0 for the Bolt channel, the smallest set with which Solaar, OpenLogi and the like show a name and
// the battery. A message is 19 bytes: device, feature, function and software in one byte, 16 bytes of data.
#include <string.h>
#include "chip.h"
#include "settings.h"
#include "flow.h"
#include "ble.h"
#include "link.h"

enum { ROOT, FEATURES, INFORMATION, TITLE, BATTERY, LIVE, COUNT };            // places in the table below
enum { INVALID_ARGUMENT=2, BUSY=8, INVALID_FEATURE=6, INVALID_FUNCTION };
static const struct { uint8_t high, low, version; } features[COUNT]={{0,0,0},{0,1,0},{0,3,2},{0,5,0},{0x10,4,0},{0xf8,0x40,0}};     // the last is our own
static uint8_t queue[4][HIDPP_SIZE], head, count, device=0xff;
static uint16_t told;                   // what the computer knows about the battery

// Percent, and the state above it: 0 on battery, 1 charging, 3 full. 255 percent: not measured yet.
static uint16_t state(void) {
    return power_percent()|(!power_cable() ? 0 : power_full() ? 3 : 1)<<8;
}
static void battery(uint8_t *d) {
    uint16_t now=state();
    uint8_t percent=now;
    d[0]=percent;
    d[1]=percent>=90 ? 8 : percent>20 ? 4 : percent>10 ? 2 : 1;         // full, good, low, critical
    d[2]=now>>8;
    told=now;
}

static uint8_t answer(unsigned feature, unsigned function, uint8_t *d) {        // d: the question, then the answer
    uint8_t a=d[0], b=d[1], c=d[2];
    memset(d,0,16);
    switch (feature<<4|function) {
        case ROOT<<4:                   // where is this feature? 0: nowhere
            for (unsigned i=1; i<COUNT; ++i)
                if (features[i].high==a && features[i].low==b) { d[0]=i; d[2]=features[i].version; }
            return 0;
        case ROOT<<4|1: d[0]=4; d[1]=5; d[2]=c; return 0;               // protocol 4.5, and the same byte back
        case FEATURES<<4: d[0]=COUNT-1; return 0;
        case FEATURES<<4|1:
            if (a>=COUNT) return INVALID_ARGUMENT;
            d[0]=features[a].high; d[1]=features[a].low; d[3]=features[a].version;
            return 0;
        case INFORMATION<<4:            // one firmware, a number of its own, Bluetooth LE, the product
            d[0]=1;
            memcpy(d+1,memory.base,4);
            d[6]=2;
            d[7]=bolt_product[4]; d[8]=bolt_product[3];
            return 0;
        case INFORMATION<<4|1:
            if (a) return INVALID_ARGUMENT;
            memcpy(d+1,"FL8",3);
            d[5]=VERSION; d[8]=1;
            return 0;
        case TITLE<<4: d[0]=sizeof NAME-1; return 0;
        case TITLE<<4|1:
            for (unsigned i=0; i<16 && a+i<sizeof NAME-1; ++i) d[i]=NAME[a+i];
            return 0;
        case TITLE<<4|2: return 0;      // a keyboard
        case BATTERY<<4: d[0]=15; d[1]=3; return 0;     // four levels, can be charged, knows the percentage
        case LIVE<<4: {                 // how the radio is doing, for tools/bolt.py: 16 bytes of the Report
            Report r;
            air_report(&r);
            for (unsigned i=0; i<16 && a*16u+i<sizeof r; ++i) d[i]=((const uint8_t *)&r)[a*16u+i];
            return 0;
        }
        case LIVE<<4|1: {
            memcpy(d,&link_count.bad,16);
            link_count.wait=link_count.silent=0;        // since the last question
            return 0;
        }
        case BATTERY<<4|1:
            if (power_percent()>100) return BUSY;
            battery(d);
            return 0;
    }
    return feature<COUNT ? INVALID_FUNCTION : INVALID_FEATURE;
}

static uint8_t *place(void) { return count<4 ? queue[(head+count++)&3] : 0; }
void hidpp_reset(void) { count=0; told=255; }
void hidpp_question(const uint8_t *q) {
    uint8_t *to=place();
    if (!to) return;                    // nobody asks that fast, and everybody repeats
    memcpy(to,q,HIDPP_SIZE);
    device=q[0];
    uint8_t why=answer(q[1],q[2]>>4,to+3);
    if (!why) return;
    memset(to+1,0,HIDPP_SIZE-1);
    to[1]=0xff; to[2]=q[1]; to[3]=q[2]; to[4]=why;
}
const uint8_t *hidpp_next(void) {
    // Somebody has asked for the battery before, so a change is told.
    if (!count && (told&255)<=100 && power_percent()<=100 && state()!=told) {
        uint8_t *to=place();
        memset(to,0,HIDPP_SIZE);
        to[0]=device; to[1]=BATTERY;
        battery(to+3);
    }
    if (!count) return 0;
    const uint8_t *from=queue[head];
    head=(head+1)&3;
    --count;
    return from;
}
