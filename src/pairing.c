// SPDX-License-Identifier: MIT
// Pairing with a computer, the only way this keyboard offers: LE Secure Connections with a code
// that the computer shows and that is typed here. Core Specification, volume 3, part H.
#include <string.h>
#include "chip.h"
#include "settings.h"
#include "flow.h"
#include "ble.h"
#include "crypto.h"
#include "uECC.h"

enum { REQUEST=1, RESPONSE, CONFIRM, RANDOM, FAILED, IDENTITY=8, ADDRESS, PUBLIC_KEY=12, DHKEY_CHECK, KEYPRESS };
enum { NO_OOB=2, REQUIREMENTS, CONFIRM_FAILED, KEY_SIZE=6, NOT_SUPPORTED, UNSPECIFIED, INVALID=10, DHKEY_FAILED };
enum { ENTRY_MS=25000, PATIENCE_MS=30000, ROUNDS=20 };
static struct {
    enum { IDLE, KEY, CODE, CONFIRMS, RANDOMS, CHECK, PAIRED } stage;
    bool confirm_waits;                 // the first one came before the code was typed
    uint8_t round, give, them[7], us[7];                // what to give at the end, addresses with their type
    uint8_t their_io[3], theirs[64], ours[64], secret[32];      // numbers have their high byte first
    uint8_t na[16], nb[16], confirm[16], key[16];
    uint32_t code, since;
    uint8_t digits, last, stable;
} p;
static const uint8_t our_io[3]={0x0d,0,2};              // bonding, code, Secure Connections; no OOB; only a keyboard

static void reversed(uint8_t *to, const uint8_t *from, unsigned n) {
    for (unsigned i=0; i<n; ++i) to[i]=from[n-1-i];
}
static void answer(uint8_t what, const uint8_t *data, unsigned size) {  // data with the high byte first
    uint8_t *out=ble_out();
    out[0]=what;
    reversed(out+1,data,size);
    ble_send(CID_PAIRING,size+1);
}
void pairing_reset(void) { memset(&p,0,sizeof p); }
static void fail(uint8_t why) {
    pairing_reset();
    if (memory.bolt.selected) memory.session.local_error=why;
    answer(FAILED,&why,1);
}
bool pairing_entering(void) { return p.stage==CODE; }
const uint8_t *pairing_key(void) { return p.stage==PAIRED ? p.key : 0; }

static void f4(const uint8_t *u, const uint8_t *v, const uint8_t x[16], uint8_t z, uint8_t out[16]) {
    uint8_t m[65];
    memcpy(m,u,32); memcpy(m+32,v,32);
    m[64]=z;
    cmac(x,m,65,out);
}
static void f5(const uint8_t w[32], uint8_t mac_key[16], uint8_t key[16]) {
    static const uint8_t salt[16]={0x6c,0x88,0x83,0x91,0xaa,0xf5,0xa5,0x38,0x60,0x37,0x0b,0xdb,0x5a,0x60,0x83,0xbe};
    uint8_t t[16], m[53]={0,'b','t','l','e'};
    cmac(salt,w,32,t);
    memcpy(m+5,p.na,16); memcpy(m+21,p.nb,16);
    memcpy(m+37,p.them,7); memcpy(m+44,p.us,7);
    m[51]=1;
    cmac(t,m,53,mac_key);
    m[0]=1;
    cmac(t,m,53,key);
}
static void f6(const uint8_t w[16], bool us, uint8_t out[16]) {
    uint8_t m[65]={0};
    memcpy(m,us ? p.nb : p.na,16); memcpy(m+16,us ? p.na : p.nb,16);
    for (unsigned i=0; i<4; ++i) m[44+i]=p.code>>(24-8*i);
    memcpy(m+48,us ? our_io : p.their_io,3);
    memcpy(m+51,us ? p.us : p.them,7); memcpy(m+58,us ? p.them : p.us,7);
    cmac(w,m,65,out);
}
static uint8_t bit(void) { return 0x80|(p.code>>p.round&1); }   // one bit of the code in every round

static int rng(uint8_t *data, unsigned size) { random_bytes(data,size); return 1; }

static void confirm(void) {
    uint8_t c[16];
    p.confirm_waits=false;
    p.stage=RANDOMS;
    random_bytes(p.nb,16);
    f4(p.ours,p.theirs,p.nb,bit(),c);
    answer(CONFIRM,c,16);
}

void pairing_received(const uint8_t *in, unsigned size) {
    static const uint8_t length[]={0,7,7,17,17,2,17,11,17,8,17,2,65,17,2};
    if (!size || in[0]>=sizeof length || !in[0]) { fail(NOT_SUPPORTED); return; }
    if (size!=length[in[0]]) { fail(INVALID); return; }
    p.since=time_ms();
    uint8_t c[16];
    if (memory.bolt.selected) {
        memory.session.smp=in[0];
        if (in[0]==FAILED) memory.session.peer_error=in[1];
    }
    switch (in[0]) {
        case REQUEST:
            pairing_reset();
            p.since=time_ms();
            if (in[1]>4 || in[2]>1 || in[4]>16) { fail(INVALID); return; }
            if (in[2]) { fail(NO_OOB); return; }
            if (in[4]<16) { fail(KEY_SIZE); return; }
            if (in[1]==3 || !(in[3]&8)) { fail(REQUIREMENTS); return; }  // it cannot show a code, or only the old way
            p.their_io[0]=in[3]; p.their_io[1]=in[2]; p.their_io[2]=in[1];
            p.give=in[6]&2;                             // the identity of each side, theirs is not needed
            ble_addresses(p.them,p.us);
            answer(RESPONSE,(const uint8_t[]){p.give,in[5]&2,16,our_io[0],our_io[1],our_io[2]},6);
            p.stage=KEY;
            return;
        case PUBLIC_KEY:
            if (p.stage!=KEY) break;
            reversed(p.theirs,in+1,32); reversed(p.theirs+32,in+33,32);
            uECC_set_rng(rng);
            if (!uECC_valid_public_key(p.theirs) || !uECC_make_key(p.ours,p.secret) || !memcmp(p.ours,p.theirs,32)) {
                fail(DHKEY_FAILED);
                return;
            }
            uint8_t *out=ble_out();
            out[0]=PUBLIC_KEY;
            reversed(out+1,p.ours,32); reversed(out+33,p.ours+32,32);
            ble_send(CID_PAIRING,65);
            p.stage=CODE;
            p.last=p.stable=255;                        // keys have to be released first
            p.since=time_ms();
            return;
        case CONFIRM:
            if ((p.stage!=CODE && p.stage!=CONFIRMS) || p.confirm_waits) break;
            reversed(p.confirm,in+1,16);
            p.confirm_waits=true;
            return;
        case RANDOM:
            if (p.stage!=RANDOMS) break;
            reversed(p.na,in+1,16);
            f4(p.theirs,p.ours,p.na,bit(),c);
            if (memcmp(c,p.confirm,16)) { fail(CONFIRM_FAILED); return; }
            answer(RANDOM,p.nb,16);
            p.stage=++p.round<ROUNDS ? CONFIRMS : CHECK;
            return;
        case DHKEY_CHECK: {
            if (p.stage!=CHECK) break;
            uint8_t shared[32], mac_key[16], got[16];
            reversed(got,in+1,16);
            bool ok=uECC_shared_secret(p.theirs,p.secret,shared);
            f5(shared,mac_key,p.key);
            memset(shared,0,32); memset(p.secret,0,32);
            f6(mac_key,false,c);
            if (!ok || memcmp(c,got,16)) { fail(DHKEY_FAILED); return; }
            f6(mac_key,true,c);
            answer(DHKEY_CHECK,c,16);
            p.stage=PAIRED;                             // the computer starts the encryption now
            return;
        }
        case FAILED: pairing_reset(); return;
        case ADDRESS:
            if (memory.bolt.selected && memory.bolt.paired && memcmp(memory.bolt.peer,in+1,7)) {
                memcpy(memory.bolt.peer,in+1,7);
                memory.bolt.peer[0]&=1;
                memory_save();
            }
            return;
        case IDENTITY: case KEYPRESS: return;
        default: fail(NOT_SUPPORTED); return;
    }
    fail(UNSPECIFIED);                                  // out of order
}

// The switches belong to the code alone, nothing of QMK or Vial sees them.
void pairing_scan(const uint16_t rows[6]) {
    uint8_t key=0;                                      // 1..10 digits, 11 Enter, 12 Escape, 255 others
    for (unsigned r=0; r<6; ++r)
        for (unsigned c=0; c<15; ++c)
            if (rows[r]>>c&1) key=key ? 255 : r==1 && c>=1 && c<=10 ? c : r==5 && c==12 ? 11 : !r && !c ? 12 : 255;
    if (key!=p.last) { p.last=key; return; }            // two equal samples
    uint8_t old=p.stable;
    p.stable=key;
    if (old || !key) return;
    if (key<=10 && p.digits<6) { p.code=p.code*10+key%10; ++p.digits; }
    else if (key==11 && p.digits==6) {
        p.stage=CONFIRMS;
        p.since=time_ms();
    } else if (key==12) p.since=time_ms()-ENTRY_MS;
}

bool pairing_step(bool bonded) {
    if (p.stage==IDLE) return true;
    if (p.stage==CONFIRMS && p.confirm_waits && !ble_sending()) confirm();
    if (bonded && p.give && !ble_sending()) {
        if (p.give==2) {
            answer(IDENTITY,memory.root,16);
            p.give=1;
        } else {
            uint8_t a[7];
            memcpy(a,p.us+1,6);
            a[6]=p.us[0];
            answer(ADDRESS,a,7);
            p.give=0;
        }
    }
    if (bonded) return true;
    return time_ms()-p.since<(p.stage==CODE ? ENTRY_MS : PATIENCE_MS);
}
