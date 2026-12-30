// SPDX-License-Identifier: GPL-2.0-or-later
// USB: a keyboard, the extra reports and Vial's channel. Polled, without interrupts.
#include "chip.h"
#include "settings.h"
#include "flow.h"

#define INDEX USB(0x0e)
#define CSR USB(0x11)
#define FIFO(n) USB(0x20+4*(n))
enum { SUSPEND=1, RESUME=2, RESET=4, SOF=8 };
enum { RX_READY=1, TX_READY=2, DATA_END=8, SETUP_END=16, SEND_STALL=32, CLEAR_RX=64, CLEAR_SETUP=128 };
enum { ENDPOINTS=3, CAPACITY=128 };

bool boot_protocol;
uint8_t configured, mac_layout, idle_rate, media_idle, leds;
static bool suspended, remote_wakeup, wake_ready;
static uint8_t halted;                  // bits 1..3 for IN, bit 7 for the OUT endpoint of Vial

// --- descriptors -----------------------------------------------------------------

static const uint8_t device[]={18,1,0,2,0,0,0,64, 9,0x12,2,0, 0,1,1,2,3,1};
static const uint8_t keys_map[]={
    0x05,1, 0x09,6, 0xa1,1,             // modifiers, five lights, a bit for every key
    0x05,7, 0x19,0xe0, 0x29,0xe7, 0x15,0, 0x25,1, 0x75,1, 0x95,8, 0x81,2,
    0x95,5, 0x75,1, 0x05,8, 0x19,1, 0x29,5, 0x91,2, 0x95,1, 0x75,3, 0x91,1,
    0x05,7, 0x19,0, 0x2a,223,0, 0x75,1, 0x95,224, 0x81,2, 0xc0
};
#define EXTRA \
    /* 1: one media key of 16 bits */ \
    0x05,0x0c, 0x09,1, 0xa1,1, 0x85,MEDIA, 0x15,0, 0x26,0xff,3, 0x19,0, 0x2a,0xff,3, 0x75,16, 0x95,1, 0x81,0, 0xc0, \
    /* 2: power, sleep, wake */ \
    0x05,1, 0x09,0x80, 0xa1,1, 0x85,SYSTEM, 0x19,0x81, 0x29,0x83, 0x15,0, 0x25,1, 0x75,1, 0x95,3, 0x81,2, 0x95,5, 0x81,1, 0xc0, \
    /* 3: mouse with eight buttons and both wheels */ \
    0x05,1, 0x09,2, 0xa1,1, 0x85,MOUSE, 0x09,1, 0xa1,0, \
        0x05,9, 0x19,1, 0x29,8, 0x15,0, 0x25,1, 0x95,8, 0x75,1, 0x81,2, \
        0x05,1, 0x09,0x30, 0x09,0x31, 0x09,0x38, 0x15,0x81, 0x25,0x7f, 0x95,3, 0x75,8, 0x81,6, \
        0x05,0x0c, 0x0a,0x38,2, 0x95,1, 0x81,6, 0xc0, 0xc0
enum { EXTRA_SIZE=sizeof (const uint8_t[]){EXTRA} };
const uint8_t report_map[]={
    // 4: modifiers, a reserved byte, six keys. Out: five lights.
    0x05,1, 0x09,6, 0xa1,1, 0x85,4,
        0x05,7, 0x19,0xe0, 0x29,0xe7, 0x15,0, 0x25,1, 0x75,1, 0x95,8, 0x81,2, 0x95,1, 0x75,8, 0x81,1,
        0x95,5, 0x75,1, 0x05,8, 0x19,1, 0x29,5, 0x91,2, 0x95,1, 0x75,3, 0x91,1,
        0x95,6, 0x75,8, 0x15,0, 0x26,0xff,0, 0x05,7, 0x19,0, 0x2a,0xff,0, 0x81,0, 0xc0,
    EXTRA
};
unsigned report_map_size(void) { return sizeof report_map; }
#define EXTRA_MAP (report_map+sizeof report_map-EXTRA_SIZE)
static const uint8_t vial_map[]={
    0x06,0x60,0xff, 0x09,0x61, 0xa1,1, 0x15,0, 0x26,0xff,0, 0x75,8,
    0x95,32, 0x09,0x62, 0x81,2, 0x95,32, 0x09,0x63, 0x91,2, 0xc0
};
#define INTERFACE(n,class,protocol,map,packet) \
    9,4,n,0,1,3,class,protocol,0, 9,0x21,0x11,1,0,1,0x22,map,0, 7,5,0x81+(n),3,packet,0,1
static const uint8_t config[]={
    9,2,84,0,3,1,0,0xa0,0xf7,
    INTERFACE(0,1,1,sizeof keys_map,KEY_BYTES), INTERFACE(1,0,0,EXTRA_SIZE,6), INTERFACE(2,0,0,sizeof vial_map,32)
};
_Static_assert(sizeof config==84,"length in the header");
static const char *const strings[]={"\x09\x04","QMK","Flow84 Vial","vial:f64c2b3c"};    // Vial finds its keyboards by the last

// --- requests ------------------------------------------------------------------------

// macOS reads each string as two bytes, then in full, four requests in total.
// Windows never reads two bytes. A four-byte read comes from other computers.
static struct { uint8_t reads, two, four, all; bool decided; } seen;
static void observe(unsigned length) {
    if (seen.decided || seen.reads==30) return;
    ++seen.reads;
    if (length==2) ++seen.two;
    if (length==4) ++seen.four;
    if (length==255) ++seen.all;
    if (seen.two>=2 && !seen.four) mac_layout=seen.decided=true;
    else if (!seen.two && seen.four && seen.all>=2) seen.decided=true;
}

void usb_reset(void) {
    configured=mac_layout=idle_rate=media_idle=leds=halted=0;
    boot_protocol=remote_wakeup=false;
    seen=(typeof(seen)){0};
    keyboard_reset();
}

static unsigned halt_bit(unsigned endpoint) {
    if (endpoint>0x80 && endpoint<=0x80+ENDPOINTS) return 1u<<(endpoint&15);
    return endpoint==ENDPOINTS ? 1u<<7 : 0;
}
static int byte(uint8_t *out, unsigned value) { *out=value; return 1; }
static int pair(uint8_t *out, unsigned value) { out[0]=value; out[1]=0; return 2; }

static int descriptor(unsigned value, unsigned index, unsigned length, uint8_t *out) {
    const uint8_t *data=0;
    unsigned n=0;
    if (value>>8==3) {
        const char *s=strings[value&3];
        if (value>0x303) return -1;
        observe(length);
        n=2;
        do { out[n]=*s++; out[n+1]=value&3 ? 0 : *s++; n+=2; } while (*s);
        out[0]=n; out[1]=3;
        return n;
    }
    if (index) return -1;
    if (value==0x100) { data=device; n=sizeof device; }
    if (value==0x200) { data=config; n=sizeof config; }
    for (unsigned i=0; i<n; ++i) out[i]=data[i];
    return data ? (int)n : -1;
}

// Returns the length of the reply, or a negative number for a stall. A request that
// changes something is checked first, and takes effect at its end, with commit.
static int control(const uint8_t q[8], uint8_t *out, uint8_t data, bool commit) {
    unsigned value=q[2]|q[3]<<8, index=q[4]|q[5]<<8, length=q[6]|q[7]<<8;
    static const struct { const uint8_t *map; uint8_t size; } maps[3]={
        {keys_map,sizeof keys_map},{EXTRA_MAP,EXTRA_SIZE},{vial_map,sizeof vial_map}};
#define WHEN(condition) if (!(condition)) return -1
    switch (q[0]<<8|q[1]) {
        // The standard device requests
        case 0x8006: return descriptor(value,index,length,out);
        case 0x8000: WHEN(!value && !index && length==2); return pair(out,remote_wakeup<<1);
        case 0x0005: WHEN(value<=127 && !index && !length && !configured); return 0;
        case 0x0009:
            WHEN(value<=1 && !index && !length);
            if (commit) {
                configured=value;
                halted=idle_rate=media_idle=leds=0;
                boot_protocol=false;
                keyboard_reset();
            }
            return 0;
        case 0x8008: WHEN(!value && !index && length==1); return byte(out,configured);
        case 0x0001: case 0x0003:
            WHEN(value==1 && !index && !length);
            if (commit) remote_wakeup=q[1]==3;
            return 0;
        case 0x8106: {
            WHEN(index<3 && (value==0x2200 || value==0x2100));
            const uint8_t *from=value==0x2200 ? maps[index].map : config+18+25*index;
            unsigned n=value==0x2200 ? maps[index].size : 9;
            for (unsigned i=0; i<n; ++i) out[i]=from[i];
            return n;
        }
    }
    WHEN(configured);
    switch (q[0]<<8|q[1]) {
        case 0x8100: WHEN(!value && index<3 && length==2); return pair(out,0);
        case 0x810a: WHEN(!value && index<3 && length==1); return byte(out,0);
        case 0x010b: WHEN(!value && index<3 && !length); return 0;
        case 0x8200: WHEN(!value && length==2 && (halt_bit(index) || !(index&0x7f))); return pair(out,(halted&halt_bit(index))!=0);
        case 0x0201: case 0x0203:
            WHEN(!value && !length && halt_bit(index));
            if (commit) halted=q[1]==3 ? halted|halt_bit(index) : halted&~halt_bit(index);
            return 0;
        // The class requests of the keyboard (index 0) and the extra reports (index 1)
        case 0xa101:
            if (!index && value==0x100) { keyboard_state(out); return boot_protocol ? 8 : KEY_BYTES; }
            if (!index && value==0x200) return byte(out,leds);
            WHEN(index==1 && (value==0x100+MEDIA || value==0x100+SYSTEM));
            out[0]=value;
            if (value==0x100+SYSTEM) { uint8_t media[2]; extra_state(media,out+1); return 2; }
            uint8_t system;
            extra_state(out+1,&system);
            return 3;
        case 0x2109:
            WHEN(!index && value==0x200 && length==1);
            if (commit) leds=data&31;
            return 0;
        case 0xa102: WHEN(index<2 && !value && length==1); return byte(out,index ? media_idle : idle_rate);
        case 0x210a:
            WHEN(index<2 && !length && !q[2]);
            if (commit) *(index ? &media_idle : &idle_rate)=q[3];
            return 0;
        case 0xa103: WHEN(!index && !value && length==1); return byte(out,!boot_protocol);
        case 0x210b:
            WHEN(!index && !length && value<=1);
            if (commit) { boot_protocol=!value; keyboard_again(); }
            return 0;
    }
    return -1;
}

// --- control endpoint -------------------------------------------------------------------

// The stock application and the update loader agree on this protocol. It is not the
// textbook one of this controller: writing zero releases a received packet, there is
// no 0x40 acknowledge, and a status stage is an empty packet after a flush.
static enum { SETUP, DATA, STATUS } stage;
static uint8_t setup[8], reply[CAPACITY], from, left, output, request[32];
static bool requested;                  // by Vial or the tools

static void release_packet(void) {      // a reply that comes too early is answered with a stall by the chip
    CSR=0;
    for (unsigned i=0; i<200 && (CSR&RX_READY); ++i) {}
    for (unsigned i=0; i<60; ++i) __asm__ volatile("nop");
}
static void send_reply(void) {
    unsigned n=left>64 ? 64 : left;
    for (unsigned i=0; i<n; ++i) FIFO(0)=reply[from+i];
    from+=n;
    left-=n;
    CSR=left ? TX_READY : TX_READY|DATA_END;
}
static void status_stage(void) {
    USB(0x12)=1;
    CSR=TX_READY|DATA_END;
    stage=STATUS;
}
static void commit_write(void) {
    stage=SETUP;
    control(setup,reply,output,true);
    unsigned what=setup[0]<<8|setup[1];
    if (what==0x210b) { INDEX=1; CSR=8; }       // a packet in the previous format
    if (what==5) USB(0)=setup[2];
    if (what==9) {
        requested=false;
        for (unsigned ep=1; ep<=ENDPOINTS; ++ep) {
            INDEX=ep;
            USB(0x10)=ep==2 ? 1 : 4;            // buffers in units of eight bytes
            USB(0x12)=0x20;
            CSR=8;
            if (configured) USB(7)|=1u<<ep;
            else USB(7)&=~(1u<<ep);
        }
    }
    if (setup[0]==2) {                          // endpoint halt, unused by the stock: standard bits
        bool on=setup[1]==3;
        INDEX=setup[4]&15;
        if (setup[4]&0x80) { CSR=8; CSR=on ? 0x10 : 0x40; }
        else USB(0x14)=on ? 0x20 : 0x80;
    }
    INDEX=0;
}
static void endpoint_zero(void) {
    INDEX=0;
    uint8_t state=CSR;
    (void)USB(0x12);
    // Any event after the status packet ends the request. TX_READY still reads as set for
    // the empty packet: waiting for it would mean that the new address is never applied.
    if (stage==STATUS) commit_write();
    // The chip can report a received packet of length zero, which is none (0x18008).
    unsigned count=state&RX_READY ? USB(0x16)|USB(0x17)<<8 : 0;
    if (!count) {
        if ((state&(RX_READY|SETUP_END))==SETUP_END) {
            CSR=CLEAR_SETUP;
            stage=SETUP;
            left=0;
        } else if (left) send_reply();
        return;
    }
    left=0;
    if (stage==DATA && count==setup[6] && count<=32) {
        for (unsigned i=0; i<count; ++i) reply[i]=FIFO(0);
        release_packet();
        output=reply[0];
        if (setup[4]==2) {
            for (unsigned i=0; i<32; ++i) request[i]=reply[i];
            requested=true;
        }
        status_stage();
        return;
    }
    for (unsigned i=0; i<count; ++i) { uint8_t byte=FIFO(0); if (count==8) setup[i]=byte; }
    if (count!=8) { CSR=0; return; }
    release_packet();
    stage=SETUP;
    bool vendor=setup[0]==0x21 && setup[1]==9 && setup[3]==2 && setup[4]==2 && setup[6]==32 &&
                !(setup[2]|setup[5]|setup[7]) && configured && !requested;
    int n=vendor ? 0 : control(setup,reply,0,false);
    unsigned length=setup[6]|setup[7]<<8;
    if (n<0 || (setup[0]&0x80 && !length)) CSR=SEND_STALL;
    else if (setup[0]&0x80) {
        from=0;
        left=(unsigned)n<length ? (unsigned)n : length;
        send_reply();
    } else if (length) {
        stage=DATA;
        USB(0x12)=1;                    // 0x184ae
        CSR=CLEAR_RX;
    } else status_stage();
}

// --- reports --------------------------------------------------------------------------------

static bool room(unsigned endpoint) {
    INDEX=endpoint;
    return !(CSR&1) && !(halted>>endpoint&1);
}
static void send(unsigned endpoint, unsigned id, const uint8_t *data, unsigned size) {
    CSR=8;
    if (id) FIFO(endpoint)=id;
    for (unsigned i=0; i<size; ++i) FIFO(endpoint)=data[i];
    CSR=1;
    if (endpoint<3) USB(0x12)|=0x20;
}
static void send_reports(void) {
    uint8_t data[KEY_BYTES];
    unsigned size;
    if (room(1) && keyboard_next(data)) send(1,0,data,boot_protocol ? 8 : KEY_BYTES);
    if (!room(2)) return;
    unsigned id=extra_next(data,&size);
    if (id) send(2,id,data,size);
}
void raw_hid_send(uint8_t *data, uint8_t length) { if (room(3)) send(3,0,data,length); }

// --- events ----------------------------------------------------------------------------------

static uint8_t bus, tx;                 // events that wait
static void poll(void) {                // the registers latch until they are read
    bus|=USB(6);
    tx|=USB(2);
    (void)USB(3);
    (void)USB(4);
    (void)USB(5);
    IRQ_PENDING=USB_IRQ;
    if (!(USB(1)&1)) USB(1)|=1;         // 0x17ec0
}

bool usb_suspended(void) { return suspended && configured; }

// Control requests and queued reports go on, keys are not scanned and requests of Vial stay
// pending. A reset or suspend is left for the main loop and ends the wait.
bool usb_pump(void) {
    static uint16_t quiet;
    if (!configured || suspended || bus&(RESET|SUSPEND)) return false;
    __asm__ volatile(".global pump_start\npump_start:\nnop" ::: "memory");
    watchdog_feed();
    poll();
    if (bus&(RESET|SUSPEND)) return false;
    if (!(bus|tx)) {
        if (++quiet<20000) return true; // far more than one frame
        quiet=0;
        return false;
    }
    quiet=0;
    uint8_t now=bus, requests=tx;
    bus=tx=0;
    if (requests&1) endpoint_zero();
    if (now&SOF) {
        tick_ms();
        lights_update(true,true,true);
        send_reports();
    }
    return true;
}

bool usb_service(void) {
    poll();
    bool work=requested && !suspended && room(3);
    if (work) {
        requested=false;
        vendor_request(request);
        if (air) return true;           // a trial went on air, the registers have no clock any more
    }
    if (!(bus|tx)) return work;
    uint8_t now=bus, requests=tx;
    bus=tx=0;
    if (now&RESET) {
        stage=SETUP;
        suspended=requested=false;
        output=left=0;
        USB(0)=0;
        usb_reset();
        lights_update(false,false,false);
        USB(7)=1;
    } else {
        if (now&SUSPEND) { suspended=true; wake_ready=false; }
        else if (now&(SOF|RESUME)) suspended=false;
        if (now&RESUME) { suspended=false; USB(15)=1; }     // 0x181a4
    }
    if (requests&1) endpoint_zero();    // also the first one after a reset, or the last before a suspend
    if (now&RESET) return true;
    if (suspended || !configured || !(now&SOF)) lights_update(!suspended && configured,false,false);
    else {
        uint16_t rows[6];
        bool pressed=false;
        scan_rows(rows);
        for (unsigned r=0; r<6; ++r) pressed|=rows[r]!=0;
        tick_ms();
        lights_update(true,pressed,true);
        keyboard_scan(rows);
        send_reports();
        profile_step();
    }
    return true;
}

// A device may drive resume for 1..15 ms, no earlier than 5 ms after the bus went idle.
// The controller reports suspend after 3 ms. Only a new key counts.
void usb_wake(void) {
    if (!any_key()) { wake_ready=true; return; }
    if (!wake_ready || !remote_wakeup) return;
    delay_ms(3);
    if (!any_key()) return;
    wake_ready=false;
    USB(1)|=4;
    delay_ms(10);
    USB(1)&=~4;
}

static void settle(void) { for (unsigned i=0; i<499; ++i) __asm__ volatile("nop"); }
void usb_start(void) {                  // 0x19564, in this order
    SYS(0x20)|=1;
    SYS(0x20)|=0x80;
    settle();
    SYS(0x20)&=~1u;
    SYS(0x20)&=~0x80u;
    USB(11)=0; USB(9)=0; USB(10)=0; USB(7)=0; USB(8)=0;
    USB(0x88)&=0x7f;
    USB(9)=15; USB(10)=0; USB(7)=15; USB(8)=0; USB(11)=0x3f;
    USB(0x84)=0;
    USB(0x80)=0;
    USB(0x9c)=0xf4;
    USB(0x80)|=1;
    settle();
    uint8_t trim=USB(0x94);
    settle();
    USB(0x94)=trim;
    settle();
    USB(0x8c)=0x77;
    USB(0)=0;
    USB(15)=1;
    IRQ_ENABLE|=USB_IRQ;
    IRQ_GATE|=3;
    USB(0x80)|=8;
    USB(1)|=1;
}
