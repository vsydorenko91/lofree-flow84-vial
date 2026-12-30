// SPDX-License-Identifier: MIT
// 84 switches: six rows driven low one after the other, 15 columns with pull-ups.
#include "chip.h"

void matrix_start(void) {
    GPIO(0)|=0xff;                      // 0x1a350: rows high, columns as inputs
    GPIO(0)&=0xff;
    GPIO(4)&=~0xff0000u;
    GPIO(0x10)|=0xfe;
    GPIO(0x10)&=0x010101ff;
    GPIO(0x14)&=~0xfe0000u;
    GPIO(4)|=0xff;
    GPIO(0x14)|=0xfe;
    GPIO(0x20)|=0x3f;
    GPIO(0x20)&=0xc0c0c0ff;
    GPIO(0x24)&=~0x3f0000u;
    GPIO(0x24)|=0x3f;
    GPIO(0)|=0xffff;                    // 0x1b4ca: without the pull-ups no switch can be read
    GPIO(4)|=0xff0000u;
    GPIO(0)&=0x00ffffffu;
    GPIO(0)|=0xff0000u;
    GPIO(0x10)|=0xfefe;
    GPIO(0x14)|=0xfe0000u;
    GPIO(0x10)&=0x01ffffffu;
    GPIO(0x10)|=0xfe0000u;
}

static uint16_t columns(uint32_t rows) {
    GPIO(0x24)=rows;
    for (unsigned i=0; i<24; ++i) __asm__ volatile("nop");  // the stock waits about as long
    unsigned a=~GPIO(4)>>8&255, b=~GPIO(0x14)>>8&255, keys=b>>4|(a&15)<<4;
    for (unsigned i=0; i<3; ++i) keys|=(b>>(3-i)&1)<<(8+i);
    for (unsigned i=0; i<4; ++i) keys|=(a>>(7-i)&1)<<(11+i);
    return keys;
}
void scan_rows(uint16_t rows[6]) {
    uint32_t idle=GPIO(0x24)|63;
    bool pressed=columns(idle&~63u);    // all rows at once: without a key that is the whole scan
    if (pressed) columns(idle);         // let the columns rise again
    for (unsigned i=0; i<6; ++i) rows[i]=pressed ? columns(idle&~(1u<<i)) : 0;
    GPIO(0x24)=idle;
}
bool any_key(void) {
    uint32_t idle=GPIO(0x24)|63;
    bool pressed=columns(idle&~63u);
    GPIO(0x24)=idle;
    return pressed;
}
