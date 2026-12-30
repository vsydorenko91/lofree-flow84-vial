// SPDX-License-Identifier: GPL-2.0-or-later
// Advertising, L2CAP, the attributes of a keyboard (HID over GATT) and its reports.
#include <string.h>
#include "chip.h"
#include "settings.h"
#include "flow.h"
#include "ble.h"
#include "link.h"
#include "radio.h"
#include "crypto.h"

#define NAME "Flow84 Vial"
enum { MTU=65, SMALL_MTU=23 };
static uint8_t in[4+MTU], out[4+MTU], address[6], mtu, subscribed, suspended, battery, connect[34], peer_kind;
static uint8_t in_have, out_size, out_sent;
static bool started, was_active, secure, ready, bonded, asked, held;
static uint32_t since, last_advert, advertising_since;

// --- packets --------------------------------------------------------------------

uint8_t *ble_out(void) { return out+4; }
bool ble_sending(void) { return out_size; }
void ble_send(unsigned channel, unsigned size) {
    out[0]=size; out[1]=0; out[2]=channel; out[3]=0;
    out_size=size+4;
    out_sent=0;
}
static void feed(void) {                // the link takes 27 bytes at a time
    while (out_size && link_can_send()) {
        unsigned n=out_size-out_sent>27 ? 27 : out_size-out_sent;
        link_send(!out_sent,out+out_sent,n);
        out_sent+=n;
        if (out_sent==out_size) out_size=0;
    }
}
static bool complete(void) { return in_have>=4 && in_have>=in[0]+4; }
bool link_ready(void) { return !complete(); }
void link_received(bool first, const uint8_t *data, unsigned size) {
    if (first) in_have=0;
    else if (!in_have) return;          // of a packet that was too long
    if (in_have+size>sizeof in || (first && (size<4 || data[1] || data[0]>MTU))) { in_have=0; return; }
    memcpy(in+in_have,data,size);
    in_have+=size;
}

// --- attributes -------------------------------------------------------------------

enum { SERVICE=0x2800, CHARACTERISTIC=0x2803, SUBSCRIPTION=0x2902, REFERENCE=0x2908 };
enum { READ=2, COMMAND=4, WRITE=8, NOTIFY=16, SECRET=128 };     // SECRET: only for a paired computer
enum { KEYS=4, OUTPUT=2 };                                      // report numbers as in report_map
static uint8_t keys[8], media[2], system_keys, mouse[5], lights, state[2*sizeof(Report)];
static const uint8_t product[]={2,9,0x12,2,0,3,0}, information[]={0x11,1,0,2};
#define VALUE(x) sizeof x,.value=x
#define REPORT(how,x,length) {CHARACTERISTIC}, {0x2a4d,SECRET|READ|(how),length,.value=x}
#define SUBSCRIBED(n) {SUBSCRIPTION,SECRET|READ|WRITE,2,.number=n}
static const struct { uint16_t type; uint8_t flags, size; union { const uint8_t *value; uint32_t number; }; } table[]={
    {SERVICE,READ,2,.number=0x1800},
        {CHARACTERISTIC}, {0x2a00,READ,sizeof NAME-1,.value=(const uint8_t *)NAME},
        {CHARACTERISTIC}, {0x2a01,READ,2,.number=0x03c1},       // looks like a keyboard
    {SERVICE,READ,2,.number=0x1801},
    {SERVICE,READ,2,.number=0x180a},
        {CHARACTERISTIC}, {0x2a50,READ,VALUE(product)},
        {CHARACTERISTIC}, {0x2a28,READ,VALUE(state)},           // the Report in hexadecimal, for tools
    {SERVICE,READ,2,.number=0x180f},
        {CHARACTERISTIC}, {0x2a19,SECRET|READ|NOTIFY,1,.value=&battery}, SUBSCRIBED(0),
    {SERVICE,READ,2,.number=0x1812},
        {CHARACTERISTIC}, {0x2a4a,READ,VALUE(information)},
        {CHARACTERISTIC}, {0x2a4b,READ,0,.value=report_map},
        {CHARACTERISTIC}, {0x2a4c,SECRET|COMMAND,1,.value=&suspended},
        REPORT(NOTIFY,keys,8), SUBSCRIBED(KEYS), {REFERENCE,READ,2,.number=KEYS|1<<8},
        REPORT(WRITE|COMMAND,&lights,1), {REFERENCE,READ,2,.number=KEYS|OUTPUT<<8},
        REPORT(NOTIFY,media,2), SUBSCRIBED(MEDIA), {REFERENCE,READ,2,.number=MEDIA|1<<8},
        REPORT(NOTIFY,&system_keys,1), SUBSCRIBED(SYSTEM), {REFERENCE,READ,2,.number=SYSTEM|1<<8},
        REPORT(NOTIFY,mouse,5), SUBSCRIBED(MOUSE), {REFERENCE,READ,2,.number=MOUSE|1<<8},
};
enum { COUNT=sizeof table/sizeof table[0] };
static unsigned handle_of(const uint8_t *value) {
    unsigned h=0;
    while (table[h].value!=value) ++h;
    return h+1;
}
static void hexadecimal(void) {
    Report now;
    air_report(&now);
    for (unsigned i=0; i<sizeof state; ++i) {
        unsigned digit=((const uint8_t *)&now)[i/2]>>(i&1 ? 0 : 4)&15;
        state[i]=digit+(digit<10 ? '0' : 'a'-10);
    }
}

// Copies a value from an offset on, as much as fits. Returns its whole size.
static unsigned value(unsigned handle, unsigned offset, uint8_t *to, unsigned room, unsigned *copied) {
    const typeof(table[0]) *a=&table[handle-1];
    uint8_t small[5]={a->number,a->number>>8};
    const uint8_t *from=small;
    unsigned size=a->size;
    if (a->type==CHARACTERISTIC) {      // what follows is described
        size=5;
        small[0]=a[1].flags&~SECRET;
        small[1]=handle+1; small[2]=0;
        small[3]=a[1].type; small[4]=a[1].type>>8;
    } else if (a->type==SUBSCRIPTION) { small[0]=subscribed>>a->number&1; small[1]=0; }
    else if (a->type!=SERVICE && a->type!=REFERENCE && a->type!=0x2a01) {
        from=a->value;
        if (from==report_map) size=report_map_size();
        if (from==state) hexadecimal();
        if (from==&battery && battery>100) size=0;      // not measured yet
    }
    *copied=0;
    while (*copied<room && offset+*copied<size) { to[*copied]=from[offset+*copied]; ++*copied; }
    return size;
}

enum { OK, INVALID_HANDLE, NO_READING, NO_WRITING, INVALID_PDU, UNAUTHENTICATED, NOT_SUPPORTED, INVALID_OFFSET,
       NOT_FOUND=10, INVALID_LENGTH=13, UNENCRYPTED=15, UNKNOWN_GROUP };
static uint8_t locked(unsigned handle) {
    if (!(table[handle-1].flags&SECRET) || secure) return OK;
    return memory.paired>>memory.slot&1 ? UNENCRYPTED : UNAUTHENTICATED;
}
static uint8_t change(unsigned handle, const uint8_t *data, unsigned size) {
    if (!handle || handle>COUNT) return INVALID_HANDLE;
    const typeof(table[0]) *a=&table[handle-1];
    if (!(a->flags&(WRITE|COMMAND))) return NO_WRITING;
    // Refusing the subscription is what makes a computer ask for the code.
    if (locked(handle)) return locked(handle);
    if (size!=a->size) return INVALID_LENGTH;
    if (a->type==SUBSCRIPTION) {
        subscribed=(subscribed&~(1u<<a->number))|(data[0]&1)<<a->number;
        battery=255;                    // tell it
    } else if (a->value==&lights) lights=data[0]&31;
    else suspended=!data[0];
    return OK;
}
static uint16_t word(const uint8_t *p) { return p[0]|p[1]<<8; }

// Answers in o, returns the size. Lists hold as many entries of one size as fit.
static unsigned attributes(const uint8_t *p, unsigned size, uint8_t *o) {
    static const uint8_t least[]={0,0,3,0,5,0,7,0,7,0,3,0,5,0,0,0,7};
    unsigned op=p[0], n=2, copied, first=size>=3 ? word(p+1) : 0, last=size>=5 ? word(p+3) : 0;
    uint8_t why=NOT_FOUND;
    if (op==0x52) { if (size>=3) change(first,p+3,size-3); return 0; }
    if (op==0x12 && size>=3) {
        why=change(first,p+3,size-3);
        o[0]=0x13;
        if (!why) return 1;
    } else if (op&0x40 || op==0x1e) return 0;           // commands and confirmations
    else if (op>=sizeof least || !least[op]) { why=NOT_SUPPORTED; first=0; }
    else if (size<least[op]) { why=INVALID_PDU; first=0; }
    else if (op==2) {                                   // size of the packets
        mtu=first<SMALL_MTU ? SMALL_MTU : first>MTU ? MTU : first;
        o[0]=3; o[1]=MTU; o[2]=0;
        return 3;
    } else if (op==0x0a || op==0x0c) {                  // read, from an offset on
        unsigned offset=op==0x0c ? last : 0;
        if (!first || first>COUNT) why=INVALID_HANDLE;
        else if (!(table[first-1].flags&READ) && table[first-1].type!=CHARACTERISTIC) why=NO_READING;
        else if ((why=locked(first))) {}
        else if (value(first,offset,o+1,mtu-1,&copied)<offset) why=INVALID_OFFSET;
        else { o[0]=op+1; return copied+1; }
    } else if (!first || first>last) why=INVALID_HANDLE;
    else {
        unsigned type=op==4 ? 0 : word(p+5), from=first;
        if (op!=4 && op!=6 && size==21) {               // the long form of the same numbers
            static const uint8_t base[12]={0xfb,0x34,0x9b,0x5f,0x80,0,0,0x80,0,0x10,0,0};
            type=memcmp(p+5,base,12) || word(p+19) ? 0xffff : word(p+17);
        }
        if (op==0x10 && type!=SERVICE) why=UNKNOWN_GROUP;
        else for (unsigned h=first; h<=last && h<=COUNT; ++h) {
            unsigned end=h, head=2, length;
            uint8_t entry[MTU];
            if (op!=4 && table[h-1].type!=type) continue;
            if (op==6 || op==0x10) {                    // a service with everything in it
                while (end<COUNT && table[end].type!=SERVICE) ++end;
                if (end==COUNT) end=0xffff;
                entry[2]=end; entry[3]=end>>8;
                head=4;
            }
            if (op==4) { entry[2]=table[h-1].type; entry[3]=table[h-1].type>>8; length=4; }
            else if (op==6) {
                if (size!=9 || type!=SERVICE || table[h-1].number!=word(p+7)) continue;
                length=4;
            } else {
                uint8_t no=locked(h);
                if (!no && !(table[h-1].flags&READ) && type!=CHARACTERISTIC) no=NO_READING;
                if (no) { if (n==2) { why=no; from=h; } break; }
                value(h,0,entry+head,mtu-2-head,&copied);
                length=head+copied;
            }
            entry[0]=h; entry[1]=h>>8;
            if (n==2) o[1]=length;
            else if (o[1]!=length) break;
            if (n+length>mtu) break;
            memcpy(o+n,entry,length);
            n+=length;
        }
        o[0]=op+1;
        if (n>2 && op==4) o[1]=1;                       // short types
        if (n>2 && op==6) { memmove(o+1,o+2,n-2); --n; }
        if (n>2) return n;
        first=from;
    }
    o[0]=1; o[1]=op; o[2]=first; o[3]=first>>8; o[4]=why;
    return 5;
}

static void received(void) {
    unsigned size=in[0], channel=word(in+2), n;
    const uint8_t *p=in+4;
    if (channel==CID_ATTRIBUTES && size) {
        n=attributes(p,size,out+4);
        if (n) ble_send(CID_ATTRIBUTES,n);
    } else if (channel==CID_PAIRING) pairing_received(p,size);
    else if (channel==CID_SIGNALS && size>=4 && p[0]!=1 && !(p[0]&1)) {         // requests: none is known here
        memcpy(out+4,(const uint8_t[]){1,p[1],2,0,0,0},6);
        ble_send(CID_SIGNALS,6);
    }
    in_have=0;
}

// --- connection ---------------------------------------------------------------------

static void own_address(void) {         // every slot is a keyboard of its own, a new generation too
    address[0]=memory.generation[memory.slot];
    address[1]=memory.slot;
    memcpy(address+2,memory.base,4);
    address[5]|=0xc0;                   // a static random address
}
void ble_addresses(uint8_t them[7], uint8_t us[7]) {
    them[0]=peer_kind; us[0]=1;
    for (unsigned i=0; i<6; ++i) { them[1+i]=connect[5-i]; us[1+i]=connect[11-i]; }
}
void link_key_wanted(const uint8_t *random_ediv) {
    static const uint8_t none[10];
    uint8_t key[16];
    const uint8_t *k=pairing_key();
    if (!k && memory.paired>>memory.slot&1) k=memory.key[memory.slot];
    if (memcmp(random_ediv,none,10)) k=0;
    for (unsigned i=0; k && i<16; ++i) key[i]=k[15-i];
    link_key(k ? key : 0);
}
void link_encrypted(void) {
    secure=true;
    if (!pairing_key()) subscribed=255; // a known computer remembers that it has subscribed
}

bool ble_patient(void) { return !link_active() && time_ms()-advertising_since>=30000; }
static uint32_t advert_pause(void) {
    uint32_t passed=time_ms()-last_advert, period=ble_patient() ? 150 : 20;       // a Mac that waits listens rarely
    return passed<period ? period-passed : 0;
}
static void advertise(void) {
    uint32_t now=time_ms();
    if (advert_pause()) return;
    last_advert=now;
    uint8_t ad[6+31]={0}, answer[6];
    static const uint8_t data[]={2,1,6, 3,3,0x12,0x18, 3,0x19,0xc1,3, sizeof NAME,9};
    unsigned size=sizeof data+sizeof NAME-1;
    memcpy(ad,address,6);
    memcpy(answer,address,6);
    memcpy(ad+6,data,sizeof data);
    memcpy(ad+6+sizeof data,NAME,sizeof NAME-1);
    for (unsigned channel=37; channel<40; ++channel) {
        RadioPacket packet={0|1<<6|(6+size)<<8,ad}, back={4|1<<6|6<<8,answer};
        if (radio_advertise(channel,packet,&back)!=5) continue;
        peer_kind=radio_heard()>>6&1;
        memcpy(connect,radio_packet,sizeof connect);
        link_start(connect);
        return;
    }
}

static void changed(void) {             // connected or not
    was_active=link_active();
    pairing_reset();
    secure=ready=bonded=asked=false;
    in_have=out_size=subscribed=suspended=lights=0;
    mtu=SMALL_MTU;
    battery=255;
    since=advertising_since=time_ms();
}
void ble_new_slot(void) {
    link_terminate(0x13);
    own_address();
    advertising_since=time_ms();
}
void ble_goodbye(uint8_t why) {
    link_terminate(why);
    for (uint32_t from=radio_clock(); link_active() && ((radio_clock()-from)&TICKS)<1600;) link_step();
}
bool ble_started(void) { return started; }
bool ble_ready(void) { return ready; }

// From inside the elliptic curve, every third of a millisecond. A telephone gives up
// after 0.7 s of silence, the calculation takes twice as long.
__attribute__((noinline)) void ecc_yield(void) {
    watchdog_feed();
    if (link_pause()<2 || link_work()) link_step();
}

// --- reports ---------------------------------------------------------------------------

static void notify(const uint8_t *value, unsigned size) {
    unsigned h=handle_of(value);
    uint8_t *o=ble_out();
    o[0]=0x1b; o[1]=h; o[2]=h>>8;
    memcpy(o+3,value,size);
    ble_send(CID_ATTRIBUTES,size+3);
}
static void reports(void) {
    uint8_t data[KEY_BYTES];
    unsigned size;
    if (ble_sending()) return;
    if (keyboard_next(data)) { memcpy(keys,data,8); notify(keys,8); return; }
    unsigned id=extra_next(data,&size);
    if (id) {
        uint8_t *to=id==MEDIA ? media : id==SYSTEM ? &system_keys : mouse;
        memcpy(to,data,size);
        if (subscribed>>id&1) notify(to,size);
        return;
    }
    uint8_t percent=power_percent();
    if (subscribed&1 && percent<=100 && percent!=battery) { battery=percent; notify(&battery,1); }
}

void ble_step(void) {
    if (!started) {
        static uint32_t tried;
        if (!random_ready()) return;                    // nothing starts without it
        if (tried==time_ms()) return;
        tried=time_ms();
        if (!radio_start()) return;
        if (!(memory.base[0]|memory.base[1]|memory.base[2]|memory.base[3])) {
            random_bytes(memory.base,4);
            random_bytes(memory.root,16);
            memory_save();
        }
        own_address();
        changed();
        started=true;
    }
    if (link_active()) link_step();
    else advertise();
    if (link_active()!=was_active) changed();
    if (!was_active) return;
    feed();
    if (complete() && !ble_sending()) received();
    if (secure && !bonded && pairing_key()) {           // keep the new key
        bonded=true;
        memcpy(memory.key[memory.slot],pairing_key(),16);
        memory.paired|=1u<<memory.slot;
        memory_save();
    }
    // A stranger that neither pairs nor encrypts does not keep the computer out.
    if (secure || pairing_entering()) since=time_ms();
    if (!pairing_step(bonded) || time_ms()-since>60000) { since=time_ms(); link_terminate(0x13); }
    bool now=secure && subscribed>>KEYS&1 && !suspended;
    if (now!=ready) {
        ready=now;
        boot_protocol=now;                              // six keys, as in the report map
        keyboard_reset();
        if (now) keyboard_again();
        held=true;                                      // a key that is down now does not count
    }
    // A Mac chooses 15 ms and 30 left out by itself, and asking again made it worse.
    if (ready && !asked && !ble_sending()) {
        asked=true;
        if (link_interval()>12 || link_latency()<20) {
            memcpy(out+4,(const uint8_t[]){0x12,1,8,0, 12,0, 12,0, 30,0, 400&255,400>>8},12);
            ble_send(CID_SIGNALS,12);
        }
    }
    leds=ready ? lights : 0;
    if (ready) reports();
    feed();
}

void ble_scan(const uint16_t rows[6]) {
    bool pressed=false;
    for (unsigned r=0; r<6; ++r) pressed|=rows[r]!=0;
    if (pairing_entering()) { held=true; pairing_scan(rows); return; }     // and its last key is not typed
    if (!pressed) held=false;
    if (!held) keyboard_scan(rows);
    if (!ready) {                                       // the keys still work the keyboard itself
        uint8_t data[KEY_BYTES];
        unsigned size;
        while (keyboard_next(data)) {}
        while (extra_next(data,&size)) {}
    }
}

unsigned ble_quiet(void) {
    if (!started || ble_sending() || complete()) return 0;
    return link_active() ? link_quiet() : advert_pause()*3;
}
unsigned ble_pause(void) {
    if (!started || ble_sending() || complete()) return 0;
    return link_active() ? link_pause() : 6;
}
