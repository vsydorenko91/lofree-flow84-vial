// SPDX-License-Identifier: MIT
// Watchdog, restart, update loader and flash. Register order as in the stock v2.52.
#include "chip.h"
#include "settings.h"

// About one millisecond per unit, measured against the stock loop at 0x192c2.
void delay_ms(unsigned ms) {
    while (ms--) {
        for (unsigned i=0; i<2900; ++i) __asm__ volatile("nop");
        watchdog_feed();
    }
}

// --- black box ---------------------------------------------------------------
// The loader leaves the end of the RAM alone, so it survives everything but a loss of power.
typedef struct { uint32_t count, ms, clock; uint8_t places[16]; } Box;
typedef struct { uint32_t magic, next; Box now, last; } Boxes;
_Static_assert(sizeof(Boxes)<=64, "black box");
#define BOX ((volatile Boxes *)0x407fc0)
uint32_t time_ms(void);
void at(uint8_t place) {
    unsigned n=BOX->next&15;
    BOX->now.places[n]=place;
    BOX->next=n+1;
}
void box_time(uint32_t clock) { BOX->now.ms=time_ms(); BOX->now.clock=clock; }
void box_start(void) {
    enum { MAGIC=0x464c4258 };
    if (BOX->magic!=MAGIC) for (unsigned i=0; i<16; ++i) ((volatile uint32_t *)BOX)[i]=0;
    else if (BOX->now.places[(BOX->next-1)&15]!=AT_PLANNED) {
        BOX->last.ms=BOX->now.ms;
        BOX->last.clock=BOX->now.clock;
        ++BOX->last.count;
        for (unsigned i=0; i<16; ++i) BOX->last.places[i]=BOX->now.places[(BOX->next+i)&15];     // oldest first
    }
    BOX->magic=MAGIC;
    at(AT_PLANNED);                     // until the first step of the main loop
}
const uint8_t *box_last(void) { return (const uint8_t *)&BOX->last; }

// --- watchdog and restart (0x19622, 0x1a7ec, 0x1933c, 0x1df14) -----------------

#define WATCHDOG REG(0x806000u)
static bool running;
static void watchdog(unsigned period) {
    WATCHDOG=0x5a0000u|period;
    WATCHDOG=0xa50000u|period;
}
void watchdog_feed(void) { if (running) watchdog(0x1770); }
void watchdog_start(void) {
    running=true;
    SYS(0x1c)=0;
    WATCHDOG=0x1770;
    watchdog_feed();
}
void watchdog_stop(void) {
    running=false;
    SYS(0x1c)=1;
    watchdog(0);
}

void usb_detach(void) {                 // 0x192f4
    if (SYS(0x20)&0x81) return;         // USB registers hang the chip while their clock is off
    USB(9)=0;
    USB(7)=0;
    USB(0x0b)=0;
    IRQ_ENABLE&=~USB_IRQ;
    USB(0x8c)=0;
    USB(0x80)=0;
    SYS(0x20)|=1;
    SYS(0x20)|=0x80;
}

__attribute__((noinline)) void restart(void) {
    at(AT_PLANNED);
    running=false;                      // armed before USB is touched: even a hang ends in a reset
    SYS(0x1c)=0;
    WATCHDOG=0x50;
    watchdog(0x50);
    usb_detach();
    for (;;) __asm__ volatile(".global loader_reset\nloader_reset:\nnop" ::: "memory");
}

// --- flash (0x1881c erase, 0x18a44 program, 0x18928 read) -------------------------

#define FLASH(offset) REG(0x803000u+(offset))
enum { READ=0, START=1, PROGRAM=1<<2, ERASE=2<<2, SETTINGS=1<<5, COMMAND=0x7c };

static bool flash(unsigned word, unsigned kind, uint32_t *data) {
    if (kind&(PROGRAM|ERASE)) at(AT_FLASH);
    watchdog_feed();
    FLASH(8)=word;
    if (kind&PROGRAM) FLASH(0xc)=*data;
    FLASH(0)=0x58a9;
    FLASH(0)=0xa958;
    FLASH(0x10)=0xa5;
    FLASH(0x14)=0xc3;
    FLASH(4)=(FLASH(4)&~COMMAND)|kind;
    FLASH(4)|=START;
    uint32_t left=2000000;              // the stock driver waits forever
    while ((FLASH(4)&START) && --left) {}
    if (!(kind&(PROGRAM|ERASE))) *data=FLASH(0xc);
    FLASH(0)=0;
    FLASH(0)=0;
    FLASH(0x10)=0;
    FLASH(0x14)=0;
    return left;
}

// The bounds are checked here, and the chip protects everything below.
bool store_erase(uint32_t address) {
    if (address<STORE || address>=STORE_END || address%SECTOR || !flash(address/4,ERASE,0)) return false;
    for (unsigned i=0; i<SECTOR; i+=4)
        if (REG(address+i)!=~0u) return false;
    return true;
}
bool store_program(uint32_t address, uint32_t word) {
    if (address<STORE || address>=STORE_END || address&3) return false;
    return flash(address/4,PROGRAM,&word) && REG(address)==word;
}

// Sector B of the settings. The stock keeps its own pairings there.
enum { SECTOR_A=0x8000, SECTOR_B=0x8080 };
void settings_read(void *data, unsigned size) {
    uint32_t *to=data;
    for (unsigned i=0; i<size/4; ++i) flash(SECTOR_B+i,SETTINGS|READ,to+i);
}
bool settings_write(const void *data, unsigned size) {
    flash(SECTOR_B,SETTINGS|ERASE,0);
    const uint32_t *from=data;
    for (unsigned i=0; i<SECTOR/4; ++i) {
        uint32_t word=i<size/4 ? from[i] : ~0u, now;
        if (word!=~0u) flash(SECTOR_B+i,SETTINGS|PROGRAM,&word);
        if (!flash(SECTOR_B+i,SETTINGS|READ,&now) || now!=(i<size/4 ? from[i] : ~0u)) return false;
    }
    return true;
}

// --- the resident update loader (3554:f800) ------------------------------------------

// It waits for an update when settings sector A holds this at byte 496.
bool loader_arm(void) {
    static const uint32_t marker[2]={0x78563412,0x1ad1bc9a};
    enum { AT=SECTOR_A+496/4 };
    for (unsigned n=0; n<4; ++n) {
        uint32_t now[2];
        if (!flash(AT,SETTINGS|READ,now) || !flash(AT+1,SETTINGS|READ,now+1)) continue;
        if (now[0]==marker[0] && now[1]==marker[1]) return true;
        if ((now[0]&now[1])!=~0u && !flash(SECTOR_A,SETTINGS|ERASE,0)) continue;
        for (unsigned i=0; i<2; ++i) { uint32_t word=marker[i]; flash(AT+i,SETTINGS|PROGRAM,&word); }
    }
    return false;
}

void loader_enter(void) {
    watchdog_stop();                    // quiet while it writes
    memory_keep();
    loader_arm();
    restart();
}
