// SPDX-License-Identifier: MIT
// The fourth slot: the own USB receiver (dongle8). Here the keyboard opens the connection, with the least interval
// of Bluetooth LE, 7.5 ms, and gives it up after a few seconds without keys. The next key opens a new one.
//
// Every packet is sealed by this program, not by the Link Layer: that needs no exchange before the first key. The key
// of a connection comes from the shared key, random bytes of the receiver (in its advertisement) and random bytes of
// the keyboard (its address).
#include <string.h>
#include "chip.h"
#include "settings.h"
#include "flow.h"
#include "ble.h"
#include "crypto.h"
#include "radio.h"

enum { INTERVAL=6, EVENT=4*INTERVAL, TIMEOUT=100, EARLY=3, PACKETS=16 };        // 7.5 ms in ticks, 1 s
enum { LISTEN=34 };                     // the receiver advertises every 10 ms
enum { KEYS=4, LIVELY=640, SELDOM=16, IDLE=16000, SEARCH=20000 };               // ticks, every 16th event, ticks, ms
ReceiverCounters receiver_count;
static struct {
    bool linked, answered, flying;
    uint8_t sn, nesn, hop, channel, silent, skip;
    uint32_t access, crc, due, traffic, sealed, opened;
    Cipher cipher;
    uint8_t size, kind, data[27];       // on its way
} r;
static struct { uint8_t size, data[9]; } queue[PACKETS];
static uint8_t head, count, peer[6], request[34];
static uint32_t wanted, pressed;        // last time somebody wanted the connection, the oldest key that waits
static bool awake;
static uint8_t lights;

bool receiver_known(void) { return memory.paired>>RECEIVER&1; }
bool receiver_chosen(void) { return air_slot()==RECEIVER; }
bool receiver_ready(void) { return r.linked && r.answered; }
bool receiver_missing(void) { return !r.linked && awake && time_ms()-wanted>1000; }
uint8_t receiver_lights(void) { return lights; }

static void put32(uint8_t *p, uint32_t v) { for (unsigned i=0; i<4; ++i) p[i]=v>>8*i; }
static bool proper(uint32_t a) {        // rules for an access address
    unsigned turns=0, same=1;
    for (unsigned i=1; i<32; ++i) {
        if ((a>>i^a>>(i-1))&1) { ++turns; same=1; } else if (++same>6) return false;
    }
    unsigned top=0;
    for (unsigned i=27; i<32; ++i) top+=(a>>i^a>>(i-1))&1;
    return turns<=24 && top>=2 && a!=0x8e89bed6;
}
static void prepare_request(void) {
    struct AES_ctx aes;
    uint8_t b[16]="Flow84 receiver";
    AES_init_ctx(&aes,memory.receiver);
    AES_ECB_encrypt(&aes,b);
    memcpy(peer,b,6);
    peer[5]|=0xc0;
    memset(&r,0,sizeof r);
    uint8_t noise[14];
    do { random_bytes(noise,14); r.access=noise[6]|noise[7]<<8|noise[8]<<16|(uint32_t)noise[9]<<24; } while (!proper(r.access));
    r.crc=noise[10]|noise[11]<<8|noise[12]<<16;
    r.hop=5+noise[13]%12;
    memcpy(request,noise,6);
    request[5]|=0xc0;
    memcpy(request+6,peer,6);
    put32(request+12,r.access);
    put32(request+16,r.crc);            // three bytes, the next one is overwritten
    memcpy(request+19,(const uint8_t[]){3, 1,0, INTERVAL,0, 0,0, TIMEOUT,0, 0xff,0xff,0xff,0xff,0x1f},14);
    request[33]=r.hop|1<<5;             // the window: 2.5 to 6.25 ms after the request
}

void receiver_reset(void) {
    r.linked=r.answered=false;
    lights=0;
    count=0;
    awake=true;
    wanted=time_ms();
    prepare_request();
}
static void lost(void) {
    ++receiver_count.lost;
    prepare_request();
}

static void search(void) {
    static uint8_t turn;
    unsigned channel=37+turn++%3;
    RadioPacket answer={5|1<<6|1<<7|34<<8,request};
    at(AT_ADVERT);
    if (!radio_find(channel,peer,answer,LISTEN)) return;
    uint32_t now=radio_clock();
    static const uint8_t iv[8]="Flow84";
    uint8_t skd[16]={0};
    if ((radio_heard()>>8&63)<18) { prepare_request(); return; }
    r.due=(now+8+3)&~3u&TICKS;          // events begin with a fourth tick
    r.linked=true;
    r.traffic=now;
    memcpy(skd,radio_packet+10,8);
    memcpy(skd+8,request,6);
    cipher_start(&r.cipher,memory.receiver,skd,iv);
    ++receiver_count.connections;
}

static void add(const uint8_t *data, unsigned size) {
    if (count==PACKETS) return;
    if (!count) pressed=time_ms();
    wanted=time_ms();
    unsigned i=(head+count++)%PACKETS;
    memcpy(queue[i].data,data,size);
    queue[i].size=size;
}

#ifdef FLOW_TRIAL
static uint32_t asked; static uint8_t took, sealing;
#endif
static void fill(void) {                // seals the next packet ahead of time
    if (!r.answered || r.flying || r.size || !count) return;
    r.size=4+queue[head].size;
    r.kind=2;
    memcpy(r.data,(const uint8_t[]){r.size,0,0x40,0},4);
    memcpy(r.data+4,queue[head].data,queue[head].size);
#ifdef FLOW_TRIAL
    uint32_t from=radio_clock();
#endif
    cipher_seal(&r.cipher,r.sealed++,true,2,r.data+4,queue[head].size);
    r.size+=4;
#ifdef FLOW_TRIAL
    sealing=radio_clock()-from;
#endif
}                                       // it leaves the queue when it has arrived

static void event(void) {
    static const uint8_t none[1];
    at(AT_EVENT);
    r.channel=(r.channel+r.hop)%37;
    ++receiver_count.events;
    uint32_t sent;
    uint32_t header=(uint32_t)(r.size ? r.kind : 1)<<16|(uint32_t)r.nesn<<18|(uint32_t)r.sn<<19;
    int got=radio_call(r.channel,r.access,r.crc,header,r.size ? r.data : none,r.size,&sent);
    if (!r.answered && !receiver_count.first) receiver_count.first=sent-r.due+1;
    r.due=(r.due+EVENT)&TICKS;
    r.flying=true;
    if (got<=0) {
        ++receiver_count.missed;
        ++r.silent;
        if (r.silent>(r.answered ? 60 : 4)) lost();
        return;
    }
    r.silent=0;
    if (!r.answered) {
        uint8_t state[KEY_BYTES], packet[9]={KEYS}, any=0;
        r.answered=true;
        keyboard_state(state);          // the receiver has let go of everything when the last connection ended
        for (unsigned i=0; i<8; ++i) any|=packet[1+i]=state[i];
        if (any && !count) add(packet,9);
    }
    uint32_t h=radio_heard();
    unsigned size=h>>8&31;
    if ((h>>2&1)!=r.sn) {               // it arrived
        r.sn^=1;
        r.flying=false;
        if (r.size) {
            r.traffic=radio_clock();
#ifdef FLOW_TRIAL
            if (asked) { took=time_ms()-asked<255 ? time_ms()-asked : 255; asked=0; }
#endif
            if (r.kind==3) { prepare_request(); awake=false; return; }
            if (count) { head=(head+1)%PACKETS; --count; }
        }
        r.size=0;
    }
    if ((h>>3&1)==r.nesn) {
        r.nesn^=1;
        uint8_t d[28];
        if (size>=9 && (h&3)==2) {
            radio_read(d,size);
            if (cipher_open(&r.cipher,r.opened++,false,2,d+4,size-8) && d[4]==1) lights=d[5]&31;
        }
    }
}

static int32_t until(void) { return (int32_t)((r.due-EARLY-radio_clock())<<4)>>4; }
void receiver_step(void) {
    if (!r.linked) {
        if (count) awake=true;
        if (!receiver_known() || !awake) return;
        if (time_ms()-wanted>SEARCH) { awake=false; count=0; return; }
        if (count && time_ms()-pressed>3000) count=0;   // old keys would surprise
        search();
        return;
    }
    fill();
    int32_t left=until();
    if (left>0) return;
    uint32_t now=radio_clock();
    while ((int32_t)((r.due-1-now)<<4)<0) {             // too late for this one
        r.channel=(r.channel+r.hop)%37;
        r.due=(r.due+EVENT)&TICKS;
        ++receiver_count.skipped;
    }
    if (until()>0) return;
    uint32_t quiet=(now-r.traffic)&TICKS;
    if (r.answered && !r.size && quiet>IDLE) {          // good bye
        r.kind=3; r.size=2; r.data[0]=2; r.data[1]=0x13;
    } else if (r.answered && !r.size && !r.flying && quiet>LIVELY && ++r.skip%SELDOM) {
        r.channel=(r.channel+r.hop)%37;
        r.due=(r.due+EVENT)&TICKS;
        return;
    }
    event();
}
unsigned receiver_pause(void) {
    if (!r.linked) return awake || count ? 0 : 6;
    int32_t left=until();
    return left>0 ? left : 0;
}
unsigned receiver_quiet(void) { return r.linked || awake || count ? 0 : TICKS/2; }

void receiver_scan(const uint16_t rows[6]) {
    for (unsigned i=0; i<6; ++i) if (rows[i]) r.traffic=radio_clock();      // a key that is held needs the connection
    uint8_t data[KEY_BYTES], packet[9];
    unsigned size, id;
    keyboard_scan(rows);
#ifdef FLOW_TRIAL
    static uint32_t told;
    uint32_t now=time_ms();
    if (asked && now-asked>4000) asked=0;
    if (!asked && now-told>=(now<15000 ? 250 : 7000)) {
        told=asked=now;
        ReceiverCounters *c=&receiver_count;
        add((const uint8_t[]){0x20,c->first,c->connections,c->missed,c->missed>>8,c->skipped,c->lost,took,sealing},9);
    }
#endif
    while (count<PACKETS && keyboard_next(data)) { packet[0]=KEYS; memcpy(packet+1,data,8); add(packet,9); }
    while (count<PACKETS && (id=extra_next(data,&size))) { packet[0]=id; memcpy(packet+1,data,size); add(packet,size+1); }
}
