// SPDX-License-Identifier: MIT
// Register meanings were worked out from the stock v2.52 start-up and from the
// published headers of the related BK3633. See RADIO.md.
#include "chip.h"
#include "radio.h"

#define XVR(n) REG(0x801400+4*(n))      // transceiver, same numbering as BK3633
#define BB(n) REG(0x826000+(n))         // clock, events, buffers
#define EVENT_MASK BB(0x28)             // low half: 1 masks an event, high half: 1 clears it
#define EVENTS BB(0x2c)
#define TX_BUFFER 0x826200
#define RX_BUFFER 0x826400
#define LE(n) REG(0x82a000+(n))
#define CONTROL LE(0)
#define ACCESS LE(0x14)
#define CRC_INIT LE(0x1c)
#define TX_HEADER LE(0x40)
#define RX_HEADER LE(0x44)
#define RX_STATE LE(0x18)               // bit 8: checksum error

enum { PHASE0=1, PHASE1=4, TIMER=0x20, RECEIVED=0x10, SENT=0x40, NOTHING=0x2000, SYNC=0x4000, SLOW=0x8000 }; // bits of EVENTS
enum { ENABLE=1, ADVERTISING=8, SEND=0x10, RUN=0x100, RESET=0x200 };
#define EVENT_BASE 0x9d20u

// 3200 Hz, 28 bits. The counter changes while it is read, so two equal readings count.
uint32_t radio_clock(void) {
    uint32_t a=BB(0x1c), b;
    while ((b=BB(0x1c))!=a) a=b;
    return a;
}

uint8_t radio_packet[40];
static uint32_t analog3, gain;
static uint8_t step, pause;

static const uint32_t analog[17]={
    0xc4b0323f,0x8295c200,0x2f22a000,0x35035262,0x5f9156cb,0x44205213,0xe4fa0b40,0xaa00ffc4,
    0x07c08005,0x70201408,0x9c2778af,0x0e67bf23,0x80009008,0xe8201c78,0x88010180,0x55281810,0x000e3635};
static const uint32_t digital[32]={
    0x8e89bed6,0x96000000,0x77f33334,0xa0000000,0x00080782,0x00200000,0x14a40505,0x0008c900,
    0x01011010,0x3c104e00,0x0e10304d,0x00000408,0x006a404d,0x082cc444,0x00000100,0,
    0x10010010,0,0,0,0,0,0,0,
    0,0,0x0012c000,0x36341048,0x01ff1c00,0,0,0};
static const uint32_t shape[16]={       // transmit pulse
    0x01000000,0x07050402,0x120f0c0a,0x221e1a16,0x35302b26,0x4b45403a,0x635d5751,0x7c767069,
    0x968f8983,0xaea8a29c,0xc5bfbab4,0xd9d4cfca,0xe9e5e1dd,0xf5f3f0ed,0xfdfbfaf8,0xfffffffe};

static void change(uint32_t address, uint32_t clear, uint32_t set) { REG(address)=(REG(address)&~clear)|set; }
#define CHANGE(reg,clear,set) change((uintptr_t)&(reg),clear,set)
static void set3(uint32_t clear, uint32_t set) { analog3=(analog3&~clear)|set; XVR(3)=analog3; }

static void restart_link(void) {
    CHANGE(CONTROL,RUN,RESET);
    for (volatile unsigned i=0; i<4; ++i) {}
    CHANGE(CONTROL,RESET,0);
}

static void baseband(void) {
    static const uint8_t key[4]={0xd2,0x32,0xd2,0x34};
    for (unsigned i=0; i<4; ++i) BB(0xfc)=(BB(0xfc)&0xffffff)|(uint32_t)key[i]<<24;
    BB(0)=0; BB(4)=0; BB(8)=~0u; BB(0xc)=~0u; BB(0x20)=0; BB(0x24)=0;
    EVENT_MASK=~0u;
    BB(0x710)=0; BB(0x48)=0; BB(0xa8)=0; BB(0xa4)=0;
    CHANGE(BB(0x60),0x7ff,0); CHANGE(BB(0x70),0x7ff,0); CHANGE(BB(0x80),0xffff,0);
    CHANGE(BB(0xa0),0x3fff,0); CHANGE(BB(0xb0),0xf7f,0);
    for (unsigned bank=0; bank<2; ++bank) {
        for (unsigned a=0x740; a<0xb40; a+=4) BB(a)=0;
        BB(0x710)^=0x800000;
    }
    BB(0x1c)=0;
    CHANGE(BB(0x48),3,0);
    CHANGE(BB(0x24),0x80000000,0x80000000);
    BB(0x10)=0;
    CHANGE(BB(0x24),0x200,0x8000);
    CHANGE(BB(0x48),0x3ff000,0xa000);
    CHANGE(BB(0xf0),9,1);
    CHANGE(BB(0x48),0,0x800000);
    CHANGE(BB(0xb0),0xf7f,0x50c);
    BB(0)=0x574f4c46; BB(4)=0xc438;     // address of the Classic part, not used on air
    CHANGE(BB(0x70),0,0x80000000);
    SYS(0x38)&=~1u;
    SYS(0x38)|=1;
    XVR(0x22)=0x77f33334; XVR(0x24)=0x00080782; XVR(0x25)=0x00200000; XVR(0x26)=0x10200505;
    XVR(0x29)=0x3c104e00; XVR(0x2a)=0x0e10304d; XVR(0x2c)=0x006a404d; XVR(0x2d)=0x082cc444;
    XVR(0x30)=gain; XVR(0x3a)=0x0012c000; XVR(0x3c)=0x01ff1c00;
    LE(0x58)=0;
    CONTROL=0x35407400;
    CHANGE(XVR(0x24),0xf800,0x14<<11);
    restart_link();
    CHANGE(BB(0x48),0x3ff000,0x20000);
    EVENT_MASK=0xffff0000|EVENT_BASE|15;
}

bool radio_start(void) {
    if (pause) { --pause; return false; }
    switch (step++) {
        case 0:
            SYS(0x18)=0;
            SYS(0x34)|=0x80;
            REG(0x84003c)=0x8010040; REG(0x840034)=0; REG(0x840030)=7;
            SYS(0x30)=2;
            pause=10;
            return false;
        case 1:
            for (unsigned i=0; i<17; ++i) XVR(i)=analog[i];
            analog3=analog[3];
            for (unsigned i=0; i<32; ++i) XVR(0x20+i)=digital[i];
            for (unsigned i=0; i<16; ++i) XVR(0x40+i)=shape[i];
            // Modulator gain. The loop is opened and the frequency step counted.
            CHANGE(XVR(0x30),3,0x10010008);
            XVR(0x26)=0x10200505;
            XVR(0x2e)=0x100;
            CHANGE(XVR(0x24),0x800207ff,0x40100780);
            CHANGE(XVR(0x25),0,1u<<12);
            pause=10;
            return false;
        case 2: CHANGE(XVR(0x25),0,1u<<11); pause=10; return false;
        case 3: CHANGE(XVR(0x25),0,1u<<13); pause=50; return false;
        case 4: set3(1u<<6,0); pause=10; return false;
        case 5: set3(0,1u<<7); pause=10; return false;
        case 6: CHANGE(XVR(0x25),0,1u<<16); pause=100; return false;
        case 7: {
            unsigned count=(XVR(0x12)&0x1fffffff)>>16, step=count ? 64000/count & 0x1ff : 0x100;
            CHANGE(XVR(0x30),0x1ff00,(step>0x100 ? 0x100 : step)<<8);
            pause=100;
            return false;
        }
        case 8:
            CHANGE(XVR(0x25),0x13800,0);
            set3(1u<<7,0);
            pause=10;
            return false;
        case 9:
            set3(0,1u<<6);
            CHANGE(XVR(0x30),11,1);
            CHANGE(XVR(0x24),1u<<20,1u<<17);
            pause=200;
            return false;
        case 10:
            CHANGE(XVR(0x24),0xc0020000,0);
            XVR(0x26)=0x10200505;
            XVR(0x2e)=200;
            gain=XVR(0x30);
            baseband();
            return false;
        default:
            step=11;
            return true;
    }
}

void radio_stop(void) {
    if (step>10) {
        CHANGE(CONTROL,SEND|ENABLE,0);
        restart_link();
        EVENT_MASK=~0u;
    }
    SYS(0x18)=0;                        // power off, as after a reset
    SYS(0x30)=0x2c;
    SYS(0x18)=1;
    step=pause=0;
}

static void enable(unsigned phases) { EVENT_MASK=0xf0000|EVENT_BASE|(~phases&15); }
static bool wait(unsigned event, unsigned ticks) {
    uint32_t from=radio_clock();
    while (((radio_clock()-from)&0xfffffff)<ticks)
        if (EVENTS&event) return true;
    return false;
}

static void clear(unsigned event) { EVENT_MASK=(uint32_t)event<<16|0xf0000|EVENT_BASE|15; }

static void copy_out(const uint8_t *data, unsigned size) {
    for (unsigned i=0; i<size; i+=4) {
        uint32_t word=0;
        for (unsigned j=0; j<4 && i+j<size; ++j) word|=(uint32_t)data[i+j]<<8*j;
        REG(TX_BUFFER+i)=word;
    }
}
void radio_read(uint8_t *data, unsigned size) {
    for (unsigned i=0; i<size; i+=4) {
        uint32_t word=REG(RX_BUFFER+i);
        for (unsigned j=0; j<4 && i+j<size; ++j) data[i+j]=word>>8*j;
    }
}
static void load(RadioPacket p) {
    CHANGE(TX_HEADER,0xffff,p.header);
    copy_out(p.data,p.header>>8);
}

// The receiver opens by itself after a transmission. A reply that is loaded in
// time leaves 150 us after the end of the received packet.
static int listen(const uint8_t *self, const RadioPacket *response) {
    if (!wait(RECEIVED|NOTHING,3)) return 0;
    if (!(EVENTS&RECEIVED)) return 0;
    if (RX_STATE>>8&1) return 0;                        // damaged
    uint32_t header=RX_HEADER;
    unsigned type=header&15, size=header>>8&63;
    if ((type!=3 && type!=5) || size<12 || size>sizeof radio_packet) return 0;
    radio_read(radio_packet,size);
    for (unsigned i=0; i<6; ++i)
        if (radio_packet[6+i]!=self[i]) return 0;
    if (type==3) {
        load(*response);
        CHANGE(CONTROL,0,SEND);
        clear(RECEIVED|SYNC|SENT);
        wait(SENT,4);
    }
    return type;
}

int radio_advertise(unsigned channel, RadioPacket packet, const RadioPacket *response) {
    at(AT_ADVERT);
    int result=0;
    CHANGE(BB(0x48),3,0);
    enable(PHASE0);
    if (!wait(PHASE0,6)) return -1;
    CHANGE(CONTROL,0,ADVERTISING);
    CHANGE(CONTROL,0,ENABLE);
    CHANGE(BB(0x20),0x40,0);
    enable(PHASE1);
    if (!wait(PHASE1,6)) return -1;
    CHANGE(CRC_INIT,0xffffff,0x555555);
    CHANGE(CONTROL,0x3f0000,channel<<16);
    ACCESS=0x8e89bed6;
    restart_link();
    CHANGE(CONTROL,0,RUN);
    load(packet);
    CHANGE(CONTROL,0,SEND);
    CHANGE(XVR(0x24),0x7f,channel==37 ? 2 : channel==38 ? 26 : 80); // 2400 MHz + n
    clear(SENT|RECEIVED|SYNC|NOTHING);
    if (wait(SENT,12)) {
        CHANGE(CONTROL,SEND,0);
        if (response) {
            CHANGE(BB(0x48),3,1);
            CHANGE(XVR(0x24),0xf800,0x14<<11);
            clear(SENT);
            result=listen(packet.data,response);
        }
    } else result=-1;
    CHANGE(CONTROL,SEND,0);
    clear(SENT|RECEIVED|SYNC|NOTHING);
    CHANGE(BB(0x48),3,0);
    restart_link();
    return result;
}

// --- data channels ----------------------------------------------------------

// One of the four slot phases wakes the processor. Interrupts stay masked, the
// halt only needs a pending source.
void radio_rest(void) {
    EVENT_MASK=0xffff0000|(0xffff&~PHASE0);      // nothing else, "nobody there" comes all the time
    IRQ_PENDING=RADIO_IRQ;
    uint32_t others=IRQ_ENABLE;
    IRQ_ENABLE=RADIO_IRQ;
    // Measured: when the event comes within microseconds of the halt, the processor never
    // wakes. The event comes with every fourth tick, so do not halt during the last one.
    while (!(EVENTS&PHASE0) && (radio_clock()&3)==3) {}
    if (!(EVENTS&PHASE0)) {
        at(AT_REST);
        SYS(0x04)=1;
        __asm__ volatile(".global radio_halt\nradio_halt:\nnop\nnop\nnop\nnop" ::: "memory");
    }
    at(AT_RESTED);
    IRQ_ENABLE=others&~RADIO_IRQ;
    EVENT_MASK=0xf0000|EVENT_BASE|15;
    IRQ_PENDING=RADIO_IRQ;
}

// 0x13b18: the baseband counts on with the slow clock and its timer ends the pause,
// in units of 2.5 ms. The rest of the chip stops, see power_doze().
static bool slow_clock(bool on) {
    CHANGE(BB(0x20),0x20,on ? 0x20 : 0);
    for (unsigned n=0; !(EVENTS&SLOW)==on; ++n) if (n>20000) return false;
    return true;
}
int radio_doze(unsigned ticks) {
    at(AT_DOZE);
    unsigned units=ticks/8;
    int late=-1;
    EVENT_MASK=~0u;
    if (slow_clock(true)) {
        EVENT_MASK=TIMER<<16|0xffff;
        at(AT_SLOW);
        uint32_t from=radio_clock();
        CHANGE(BB(0xa0),0x3fff,units);
        EVENT_MASK=0xffff&~TIMER;
        if (power_doze() && EVENTS&TIMER) late=((radio_clock()-from)&TICKS)-units*8;
        EVENT_MASK=0xffff;
    }
    at(AT_FAST);
    slow_clock(false);
    EVENT_MASK=0xffff0000|EVENT_BASE|15;
    at(AT_DOZED);
    return late;
}

unsigned radio_phase(void) {             // the address is to come 256 us into a slot
    return ((BB(0x10)&0xffff)%625+994)%625;     // the high half is something else
}

static unsigned frequency(unsigned channel) {           // 2400 MHz + n
    return channel<11 ? 4+2*channel : channel<37 ? 6+2*channel : channel==37 ? 2 : channel==38 ? 26 : 80;
}
void radio_open(unsigned channel, uint32_t access, uint32_t crc, unsigned phase) {
    CHANGE(XVR(0x24),0xf87f,frequency(channel));        // full receive gain
    CHANGE(CRC_INIT,0xffffff,crc);
    ACCESS=access;
    CHANGE(CONTROL,ADVERTISING|SEND|0x3f0000,channel<<16|ENABLE);
    restart_link();
    CHANGE(BB(0x20),0,0x40);
    BB(0x10)=phase;
    clear(SENT|RECEIVED|SYNC|NOTHING);
    CHANGE(BB(0x48),0,3);               // keep listening, do not stop after a slot
    CHANGE(CONTROL,0,RUN);
}

int radio_hear(uint32_t until, uint32_t *start) {
    uint32_t now, seen=0;
    bool sync=false;
    do {
        now=radio_clock();
        uint32_t events=EVENTS;
        if (!sync && events&(SYNC|RECEIVED)) { sync=true; seen=now; }
        if (events&RECEIVED) {
            if (start) *start=seen;
            bool bad=RX_STATE>>8&1;
            clear(RECEIVED|SYNC|NOTHING|SENT);
            return bad ? -1 : 1;
        }
    } while (((until-now)&TICKS)<TICKS/2 || (sync && ((now-seen)&TICKS)<2));
    return 0;
}

uint32_t radio_heard(void) { return RX_HEADER; }

bool radio_send(uint32_t header, const uint8_t *data, unsigned size) {
    CHANGE(CONTROL,0,SEND);
    CHANGE(TX_HEADER,0x1f1f0000,header|size<<24);
    copy_out(data,size);
    bool sent=wait(SENT,5);
    CHANGE(CONTROL,SEND,0);
    clear(SENT|RECEIVED|SYNC|NOTHING);
    return sent;
}

void radio_close(void) {
    CHANGE(CONTROL,SEND,0);
    CHANGE(BB(0x48),3,0);
    CHANGE(BB(0x20),0x40,0);
    BB(0x10)=0;
    restart_link();
    clear(SENT|RECEIVED|SYNC|NOTHING);
    CHANGE(XVR(0x24),0xf800,0x14<<11);
}

// --- the other side -----------------------------------------------------------

bool radio_find(unsigned channel, const uint8_t address[6], RadioPacket request, unsigned ticks) {
    // Measured: the receiver hears next to nothing here unless something was transmitted just before
    // (59 packets of a device against 1 in two seconds). So a short packet that asks for nothing goes first.
    const uint8_t nothing[9]={request.data[0],request.data[1],request.data[2],request.data[3],request.data[4],request.data[5],2,1,4};
    radio_advertise(channel,(RadioPacket){2|1<<6|sizeof nothing<<8,nothing},0);
    uint32_t until=radio_clock()+ticks;
    bool sent=false;
    radio_open(channel,0x8e89bed6,0x555555,0);
    load(request);                      // now, 150 us are short
    for (int got; !sent && (got=radio_hear(until,0)); ) {
        if (got<0 || (radio_heard()&15)) continue;
        uint32_t low=REG(RX_BUFFER), high=REG(RX_BUFFER+4)&0xffff;
        if (low!=(address[0]|address[1]<<8|address[2]<<16|(uint32_t)address[3]<<24) || high!=(address[4]|(uint32_t)address[5]<<8)) continue;
        load(request);
        CHANGE(CONTROL,0,ADVERTISING|SEND);
        sent=wait(SENT,5);
        CHANGE(CONTROL,SEND,0);
        radio_read(radio_packet,sizeof radio_packet);
    }
    radio_close();
    return sent;
}

int radio_call(unsigned channel, uint32_t access, uint32_t crc, uint32_t header, const uint8_t *data, unsigned size, uint32_t *when) {
    int result=-1;
    CHANGE(BB(0x48),3,0);
    enable(PHASE0);
    if (!wait(PHASE0,6)) return -1;
    CHANGE(CONTROL,ADVERTISING,ENABLE);
    CHANGE(BB(0x20),0x40,0);
    enable(PHASE1);
    if (!wait(PHASE1,6)) return -1;
    CHANGE(CRC_INIT,0xffffff,crc);
    CHANGE(CONTROL,0x3f0000,channel<<16);
    ACCESS=access;
    restart_link();
    CHANGE(CONTROL,0,RUN);
    CHANGE(TX_HEADER,0x1f1f0000,header|size<<24);
    copy_out(data,size);
    CHANGE(CONTROL,0,SEND);
    CHANGE(XVR(0x24),0x7f,frequency(channel));
    clear(SENT|RECEIVED|SYNC|NOTHING);
    if (wait(SENT,12)) {
        *when=radio_clock();
        CHANGE(CONTROL,SEND,0);
        CHANGE(BB(0x48),3,1);
        CHANGE(XVR(0x24),0xf800,0x14<<11);
        clear(SENT);
        result=!wait(RECEIVED|NOTHING,4) || !(EVENTS&RECEIVED) ? 0 : RX_STATE>>8&1 ? -1 : 1;
    }
    CHANGE(CONTROL,SEND,0);
    clear(SENT|RECEIVED|SYNC|NOTHING);
    CHANGE(BB(0x48),3,0);
    restart_link();
    return result;
}
