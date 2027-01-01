// SPDX-License-Identifier: MIT
#include <string.h>
#include "chip.h"
#include "link.h"
#include "settings.h"
#include "radio.h"
#include "crypto.h"

enum { UPDATE=0, CHANNELS, TERMINATE, ENC_REQ, ENC_RSP, START_ENC_REQ, START_ENC_RSP, UNKNOWN_RSP, FEATURE_REQ, FEATURE_RSP, PAUSE_ENC_REQ, PAUSE_ENC_RSP, VERSION, REJECT,
       PING_REQ=0x12, PING_RSP };
enum { MAX_DATA=27, QUEUE=2, INPUT=8, EARLY=3, LOST=4 };          // ticks of listening before the expected packet

// kind: 1 continued, 2 start, 3 control. ready: see in. last: nothing follows.
typedef struct { uint8_t size, kind, ready, last, data[MAX_DATA+4]; uint32_t since; } Out;

LinkCounters link_count;
static Out *current;                    // the packet on its way, 0 for an empty one
static struct {
    bool active, heard, version, leaving, farewell;
    uint8_t ending;                             // the reason, when this event is the last
    uint32_t access, crc, due, last;            // due: expected start of the next event
    uint16_t interval, latency, timeout, counter, window;
    uint16_t phase, slip;
    uint8_t leaving_reason, hop, channel, map[5], used[37], count;
    uint8_t sn, nesn;
    bool flying;                                // a packet was sent and not acknowledged
    Out queue[QUEUE];
    uint8_t head, queued;
    Out control, data, in[INPUT];               // ready: still encrypted
    uint8_t in_wr, opened_to, in_rd;
    // Encryption. Data waits while it is being started.
    bool seal, open, busy, start;
    uint32_t sealed, opened;                    // packet counters
    uint8_t skd[16], iv[8];
    Cipher cipher;
    // changes that take effect at an event number
    bool update, remap;
    uint16_t rested;
    uint8_t silent;                             // events in a row without a packet
    uint8_t tries, skip;                        // ticks of a window that are left out
    bool lost;                                  // the last event was not heard
    uint32_t traffic;                           // last time there was something to say
    uint16_t update_at, remap_at, new_interval, new_latency, new_timeout, new_offset;
    uint8_t new_window, new_map[5];
} link;

static void answer(uint8_t opcode, const void *data, unsigned size);
static unsigned le16(const uint8_t *p) { return p[0]|p[1]<<8; }
static uint32_t le24(const uint8_t *p) { return le16(p)|(uint32_t)p[2]<<16; }

static void use_map(const uint8_t *map) {
    memcpy(link.map,map,5);
    link.count=0;
    for (unsigned i=0; i<37; ++i)
        if (map[i/8]>>(i%8)&1) link.used[link.count++]=i;
}
static unsigned next_channel(void) {            // channel selection algorithm 1
    link.channel+=link.hop;
    if (link.channel>=37) link.channel-=37;
    unsigned c=link.channel;
    return link.map[c/8]>>(c%8)&1 ? c : link.used[c%link.count];
}

unsigned link_interval(void) { return link.interval; }
unsigned link_latency(void) { return link.latency; }
bool link_active(void) { return link.active; }

static void close(uint8_t reason) {
    if (!link.active) return;
    memset(&link,0,sizeof link);                // the keys too
    current=0;
    memmove(link_count.reasons+1,link_count.reasons,3);
    link_count.reasons[0]=reason;
    radio_close();
}

void link_start(const uint8_t *p) {
    uint32_t now=radio_clock();
    memset(&link,0,sizeof link);
    current=0;
    p+=12;                                      // both addresses
    link.access=le16(p)|(uint32_t)le16(p+2)<<16;
    link.crc=le24(p+4);
    link.window=p[7];
    link.interval=le16(p+10);
    link.latency=le16(p+12);
    link.timeout=le16(p+14);
    use_map(p+16);
    link.hop=p[21]&31;
    if (link.interval<6 || link.interval>3200 || link.count<2 || link.hop<5 || link.hop>16) return;
    link.due=now+4+4*le16(p+8);                 // 1.25 ms after the request, plus the offset
    link.last=link.traffic=now;
    link.active=true;
}

void link_terminate(uint8_t reason) {
    link.leaving=true;
    link.leaving_reason=reason;
}

// Moves a waiting packet to the queue for the air. The queue is encrypted ahead
// of time and in order, as the counters demand: an encryption takes longer than
// the pause before a reply, so it is done between events.
static void prepare(bool in_event) {
    if (link.queued==QUEUE || (link.seal && in_event)) return;
    if (link.start && !link.control.size) {
        link.start=false;
        link.control.kind=3;
        link.control.data[0]=START_ENC_REQ;
        link.control.size=1;
        link.open=true;                         // everything after it is encrypted
        link.opened=0;
    }
    Out *from=link.control.size ? &link.control : link.data.size && !link.busy ? &link.data : 0;
    if (!from) return;
    Out *o=&link.queue[(link.head+link.queued)%QUEUE];
    memcpy(o,from,sizeof *o);
    o->since=radio_clock();
    from->size=0;
    o->last=link.farewell && o->kind==3 && o->data[0]==TERMINATE;
    if (link.seal) {
        cipher_seal(&link.cipher,link.sealed++,false,o->kind,o->data,o->size);
        o->size+=4;
    }
    ++link.queued;
}

void link_key(const uint8_t *ltk) {
    if (!link.active || !link.busy || link.start || link.open) return;
    if (!ltk) {
        static const uint8_t missing=6;
        link.busy=false;
        link.control.size=0;                    // cannot be in use: nothing else was asked
        answer(REJECT,&missing,1);
        return;
    }
    cipher_start(&link.cipher,ltk,link.skd,link.iv);
    link.start=true;
}

static void answer(uint8_t opcode, const void *data, unsigned size) {
    if (link.control.size) return;              // the peer waits for one answer at a time
    link.control.kind=3;
    link.control.data[0]=opcode;
    if (size) memcpy(link.control.data+1,data,size);
    link.control.size=size+1;
}

static bool passed(unsigned instant) { return ((instant-link.counter)&0xffff)-1>=0x7fff; }
static void control(const uint8_t *p, unsigned size) {
    static const uint8_t features[8]={1}, version[5]={9,0xff,0xff,1,0};
    switch (p[0]) {
        case UPDATE:
            if (size!=12) return;
            ++link_count.updates;
            link.new_window=p[1];
            link.new_offset=le16(p+2);
            link.new_interval=le16(p+4);
            link.new_latency=le16(p+6);
            link.new_timeout=le16(p+8);
            link.update_at=le16(p+10);
            link.update=true;
            if (passed(link.update_at)) {
                // Heard too late. With the old interval the new time was found without it, see LOST.
                link.update=false;
                ++link_count.late;
                if (link.new_interval!=link.interval) { link.ending=0x28; return; }
                link.latency=link.new_latency;
                link.timeout=link.new_timeout;
            }
            return;
        case CHANNELS:
            if (size!=8) return;
            ++link_count.maps;
            memcpy(link.new_map,p+1,5);
            link.remap_at=le16(p+6);
            link.remap=true;
            if (passed(link.remap_at)) { link.remap=false; use_map(link.new_map); }
            return;
        case TERMINATE:
            link.ending=p[1] ? p[1] : 0x13;
            return;
        case FEATURE_REQ: answer(FEATURE_RSP,features,8); return;
        case VERSION:
            if (!link.version) { link.version=true; answer(VERSION,version,5); }
            return;
        case PING_REQ: answer(PING_RSP,0,0); return;
        case ENC_REQ: {
            if (size!=23 || link.busy || link.seal) break;
            uint8_t reply[12];                          // SKDs, IVs
            random_bytes(reply,12);
            memcpy(link.skd,p+11,8); memcpy(link.skd+8,reply,8);
            memcpy(link.iv,p+19,4); memcpy(link.iv+4,reply+8,4);
            link.busy=true;
            answer(ENC_RSP,reply,12);
            link_key_wanted(p+1);
            return;
        }
        case START_ENC_RSP:
            if (!link.open || link.seal) break;
            link.seal=true;
            link.sealed=0;
            link.busy=false;
            answer(START_ENC_RSP,0,0);
            link_encrypted();
            return;
        case PAUSE_ENC_REQ:                             // a new key on the same connection
            if (!link.seal || link.busy) break;
            link.busy=true;
            answer(PAUSE_ENC_RSP,0,0);
            link.open=false;
            return;
        case PAUSE_ENC_RSP:
            if (!link.busy || link.open) break;
            link.seal=link.busy=false;
            return;
        case UNKNOWN_RSP: case REJECT: case PING_RSP: return;
        default: break;
    }
    answer(UNKNOWN_RSP,p,1);
}

bool link_can_send(void) { return link.active && !link.data.size; }
bool link_send(bool first, const uint8_t *data, unsigned size) {
    if (!link_can_send() || !size || size>MAX_DATA) return false;
    memcpy(link.data.data,data,size);
    link.data.kind=first ? 2 : 1;
    link.data.size=size;
    return true;
}

// Also for an event that nobody listened to: changes must not be missed with it.
static void advance(void) {
    ++link.counter;
    link.due=(link.due+4*link.interval)&TICKS;
    if (link.remap && link.counter==link.remap_at) { link.remap=false; use_map(link.new_map); }
    if (link.update && link.counter==link.update_at) {
        link.update=false;
        link.due=(link.due+4*link.new_offset)&TICKS;
        link.window=link.new_window;
        link.interval=link.new_interval;
        link.latency=link.new_latency;
        link.timeout=link.new_timeout;
    }
}

// Received packets wait here in order. Commands for the link are obeyed at once,
// also when the host is busy for seconds: they are valid for a few events only.
static void digest(void) {
    while (link.opened_to!=link.in_wr) {
        Out *in=&link.in[link.opened_to%INPUT];
        if (in->ready) {                        // was encrypted
            if (in->size<5 || !cipher_open(&link.cipher,link.opened++,true,in->kind,in->data,in->size-4)) {
                close(0x3d);                    // MIC failure
                return;
            }
            in->size-=4;
            in->ready=false;
        }
        if (in->kind==3) {
            if (link.control.size) break;       // the answer needs room
            control(in->data,in->size);
            if (!link.active) return;
            in->size=0;
        }
        ++link.opened_to;
    }
    while (link.in_rd!=link.opened_to) {
        Out *in=&link.in[link.in_rd%INPUT];
        if (in->size) {
            if (!link_ready()) return;
            link_received(in->kind==2,in->data,in->size);
        }
        ++link.in_rd;
    }
}
bool link_work(void) { return link.active && (link.opened_to!=link.in_wr || link.control.size || link.start); }

// A computer that allows latency expects silence. Not while anything is on its
// way, and not across a change that takes effect at an event number.
// The Bolt receiver allows half a second of silence and then moves the time without waiting that long.
static unsigned resting(void) {
    return memory.bolt.selected && link.latency>20 ? 20 : link.latency;
}
static bool may_rest(uint32_t now) {
    if (link.queued || link.control.size || link.data.size || link.in_rd!=link.in_wr || link.busy || link.leaving) link.traffic=now;
    return link.rested<resting() && link.heard && !link.window && !link.lost && !link.update && !link.remap &&
           ((now-link.traffic)&TICKS)>1000;
}

static uint32_t begin(void) {                   // of listening for the next event
    return link.due-EARLY-1+link.skip-(link.window ? 0 : ((link.due-link.last)&TICKS)>>10);
}
unsigned link_pause(void) {
    if (!link.active) return TICKS/2;
    uint32_t left=(begin()-radio_clock())&TICKS;
    return left>TICKS/2 ? 0 : left;
}

unsigned link_quiet(void) {
    unsigned pause=link_pause();
    if (link.active && pause && may_rest(radio_clock())) pause+=4u*link.interval*(resting()-link.rested);
    return pause;
}

static unsigned third(unsigned window) { return (4*window+6)/3; }
static void run_event(void) {
    at(AT_EVENT);
    unsigned channel=next_channel();
    unsigned slack=EARLY+(((link.due-link.last)&TICKS)>>10);    // both clocks drift
    if (link.window) slack=EARLY;
    ++link_count.events;
    // The clocks differ, and over a long pause always by about the same.
    bool long_pause=link.rested>9;
    unsigned was=long_pause ? (link.phase+link.slip)%625 : link.phase;

    link.rested=0;
    link.lost=true;
    radio_open(channel,link.access,link.crc,was);
    uint32_t until=link.due+slack+4*link.window, start;
    if (link.heard && link.window) {
        // The window may be as long as the interval. Listening to its end, the next event would begin too
        // late, and a packet at the start of the window would never be heard. So a third of it at a time.
        if (link.window>2) until=link.due+link.skip+third(link.window)+2;
    }
    bool first=true;
    for (;;) {
        int got=radio_hear(until,&start);
        if (got<=0) {
            if (first) {
                if (!link.heard) link.phase^=got ? 0 : 312;     // the first packet may meet an edge
                else if (link.window) {
                    // After a change of time the packet is anywhere in the window, also at the edge of a slot.
                    // Both phases for each third.
                    link.phase=(link.phase+312)%625;
                    if (link.window>2 && !(++link.tries&1)) link.skip=link.tries%6/2*third(link.window);
                }
                if (got) ++link_count.bad; else ++link_count.missed;
                // A run of silence: the other side has a new time, and its message came while this one rested.
                // A packet that is heard badly counts too: its end may be in the next slot.
                if (!link.heard) break;
                if (link.silent<255) ++link.silent;
                if (link.silent>link_count.silent) link_count.silent=link.silent;
                if (!link.window && link.silent>=LOST) { link.window=link.interval<40 ? link.interval-1 : 40; ++link_count.searches; }
            }
            break;
        }
        if (first) {
            link.lost=false;
            if (link.silent>=LOST && link.window) { ++link_count.found; link_count.moved=(int32_t)((start-link.due)<<4)>>4; }
            link.silent=0;
            link.phase=radio_phase();       // no more here, the reply is due in 150 us
        }
        uint32_t header=radio_heard();
        unsigned size=header>>8&31, kind=header&3;
        bool more=header>>4&1, fresh=(header>>3&1)==link.nesn;
        if (link.flying && (header>>2&1)!=link.sn) {        // our last packet arrived
            link.sn^=1;
            link.flying=false;
            if (current) {
                uint32_t waited=(radio_clock()-current->since)&TICKS;
                if (waited>link_count.wait) link_count.wait=waited<65535 ? waited : 65535;
                if (current->last) link.ending=0x16;
                link.head=(link.head+1)%QUEUE;
                --link.queued;
            }
        }
        // Without room the packet is not acknowledged, and the peer repeats it.
        if (fresh && size && (uint8_t)(link.in_wr-link.in_rd)>=INPUT) { fresh=false; more=false; }
        if (fresh) link.nesn^=1;
        if (link.leaving && !link.control.size) { link.leaving=false; link.farewell=true; answer(TERMINATE,&link.leaving_reason,1); }
        // An unacknowledged packet is repeated unchanged, an empty one too.
        prepare(true);
        if (!link.flying) current=link.queued ? &link.queue[link.head] : 0;
        link.flying=true;
        static const uint8_t none[1];
        uint32_t reply=(uint32_t)(current ? current->kind : 1)<<16|(uint32_t)link.nesn<<18|(uint32_t)link.sn<<19;
        // The buffers are separate, so the payload can be read after the reply is loaded.
        bool sent=radio_send(reply,current ? current->data : none,current ? current->size : 0);
        if (first) {
            int32_t late=(int32_t)((start-link.due)<<4)>>4;
            // A time that cannot be true must not move the schedule.
            if (!link.heard || link.window || (late<=(int)slack+2 && late>=-(int)slack-2)) link.due=start;
            link.last=link.due;
            link.heard=true;
            link.window=link.skip=link.tries=0;
            first=false;
            int moved=(link.phase+625+312-was)%625-312;
            // Now and then a wrong value is read, so in small steps.
            if (long_pause) link.slip=(link.slip+625+(moved>64 ? 64 : moved<-64 ? -64 : moved)/2)%625;
        }
        if (fresh && size) {
            link.traffic=start;
            Out *in=&link.in[link.in_wr++%INPUT];
            radio_read(in->data,size);
            in->kind=kind;
            in->size=size;
            in->ready=link.open;
            if (!link.open) digest();           // cheap, and the answer can still leave in this event
        }
        // The next event must start on time.
        if (!sent || !more || link.ending || ((radio_clock()-link.due)&TICKS)+12>4u*link.interval) break;
        until=radio_clock()+3;
    }
    radio_close();
    at(AT_LINK);
    if (link.ending) { close(link.ending); return; }
    advance();
}

void link_step(void) {
    if (!link.active) return;
    uint32_t now=radio_clock(), silent=(now-link.last)&TICKS;
    if (link.heard ? silent>32u*link.timeout : silent>4u*link.interval*6+4*link.window+400) {
        close(link.heard ? 0x08 : 0x3e);        // timeout, failed to be established
        return;
    }
    digest();
    if (!link.active) return;
    prepare(false);
    now=radio_clock();
    while (((now-begin())&TICKS)<TICKS/2 && may_rest(now)) { ++link.rested; ++link_count.rested; next_channel(); advance(); }
    // Late by more than the window (a long pause of the firmware): count the event as missed.
    if (((now-begin())&TICKS)<TICKS/2) {
        if (((now-link.due-4*link.window)&TICKS)<TICKS/2 && ((now-link.due-4*link.window)&TICKS)>1) {
            ++link_count.events; ++link_count.skipped;
            next_channel();
            advance();
            return;
        }
        run_event();
    }
}
