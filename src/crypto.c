// SPDX-License-Identifier: MIT
// Encryption of the Bluetooth link (AES-CCM), CMAC for the pairing, and random numbers.
#include <string.h>
#include "crypto.h"
int power_noise(void);

static void wipe(void *p, unsigned n) { volatile uint8_t *b=p; while (n--) *b++=0; }

void cipher_start(Cipher *c, const uint8_t ltk[16], const uint8_t skd[16], const uint8_t iv[8]) {
    uint8_t key[16], text[16];
    for (unsigned i=0; i<16; ++i) { key[i]=ltk[15-i]; text[i]=skd[15-i]; }
    AES_init_ctx(&c->aes,key);
    AES_ECB_encrypt(&c->aes,text);                      // the session key
    AES_init_ctx(&c->aes,text);
    memcpy(c->iv,iv,8);
    wipe(key,16); wipe(text,16);
}

static void block(const Cipher *c, uint8_t b[16], uint8_t flags, uint32_t count, bool central, unsigned last) {
    b[0]=flags;
    for (unsigned i=0; i<4; ++i) b[1+i]=count>>8*i;
    b[5]=central ? 0x80 : 0;
    memcpy(b+6,c->iv,8);
    b[14]=0;
    b[15]=last;
    AES_ECB_encrypt(&c->aes,b);
}
static void crypt(const Cipher *c, uint32_t count, bool central, uint8_t *data, unsigned size) {
    uint8_t s[16];
    for (unsigned i=0; i<size; ++i) {
        if (!(i&15)) block(c,s,1,count,central,i/16+1);
        data[i]^=s[i&15];
    }
}
static void mic(const Cipher *c, uint32_t count, bool central, uint8_t first, const uint8_t *data, unsigned size, uint8_t out[4]) {
    uint8_t x[16], s[16];
    block(c,x,0x49,count,central,size);
    x[1]^=1;                                            // one byte of header
    x[2]^=first;
    for (unsigned i=0; i<size; ++i) {
        if (!(i&15)) AES_ECB_encrypt(&c->aes,x);
        x[i&15]^=data[i];
    }
    AES_ECB_encrypt(&c->aes,x);
    block(c,s,1,count,central,0);
    for (unsigned i=0; i<4; ++i) out[i]=x[i]^s[i];
}
void cipher_seal(const Cipher *c, uint32_t count, bool central, uint8_t first, uint8_t *data, unsigned size) {
    uint8_t tag[4];
    mic(c,count,central,first,data,size,tag);
    crypt(c,count,central,data,size);
    memcpy(data+size,tag,4);
}
bool cipher_open(const Cipher *c, uint32_t count, bool central, uint8_t first, uint8_t *data, unsigned size) {
    uint8_t tag[4], bad=0;
    crypt(c,count,central,data,size);
    mic(c,count,central,first,data,size,tag);
    for (unsigned i=0; i<4; ++i) bad|=tag[i]^data[size+i];
    return !bad;
}


// AES-CMAC, RFC 4493
static void twice(uint8_t k[16]) {
    unsigned carry=k[0]>>7;
    for (unsigned i=0; i<16; ++i) k[i]=k[i]<<1|(i<15 ? k[i+1]>>7 : 0);
    if (carry) k[15]^=0x87;
}
void cmac(const uint8_t key[16], const uint8_t *data, unsigned size, uint8_t out[16]) {
    struct AES_ctx a;
    uint8_t k[16]={0}, x[16]={0};
    AES_init_ctx(&a,key);
    AES_ECB_encrypt(&a,k);
    twice(k);
    for (unsigned i=0; i<size; ++i) {
        x[i&15]^=data[i];
        if ((i&15)==15 && i+1<size) AES_ECB_encrypt(&a,x);
    }
    if (!size || size&15) { twice(k); x[size&15]^=0x80; }
    for (unsigned i=0; i<16; ++i) x[i]^=k[i];
    AES_ECB_encrypt(&a,x);
    memcpy(out,x,16);
    wipe(&a,sizeof a); wipe(k,16);
}

// --- random numbers -------------------------------------------------------------
// Noise in the lowest bits of the battery reading. On the keyboard one reading
// carries about 0.9 bits. Only a changed reading counts here, as half a bit.
enum { ENOUGH=640 };                    // 320 bits for a pool of 256
static uint16_t changes;
static uint8_t pool[32], fill[16], at;  // key and counter block
static int before;

static void stir(void) {                // the pool is replaced, older states cannot be recovered
    struct AES_ctx a;
    uint8_t next[32];
    AES_init_ctx(&a,pool);
    for (unsigned i=0; i<16; ++i) pool[16+i]^=fill[i];
    memcpy(next,pool+16,16);
    AES_ECB_encrypt(&a,next);
    memcpy(next+16,next,16);
    next[16]^=1;
    AES_ECB_encrypt(&a,next+16);
    for (unsigned i=0; i<16; ++i) { next[i]^=fill[i]; next[16+i]^=pool[16+i]; }
    memcpy(pool,next,32);
    memset(fill,0,16);
    at=0;
    wipe(&a,sizeof a); wipe(next,32);
}
static void collect(unsigned n) {
    while (n--) {
        int v=power_noise();
        if (v<0) return;
        if (v!=before && changes<ENOUGH) ++changes;
        before=v;
        fill[at&15]=(fill[at&15]<<3|fill[at&15]>>5)^v;
        if (++at==64) stir();
    }
}
bool random_ready(void) {
    if (changes<ENOUGH) collect(64);
    return changes>=ENOUGH;
}
void random_bytes(uint8_t *data, unsigned size) {
    collect(16);
    stir();
    while (size) {
        struct AES_ctx a;
        uint8_t out[16];
        AES_init_ctx(&a,pool);
        for (unsigned i=16; i<32 && !++pool[i]; ++i) {}
        memcpy(out,pool+16,16);
        AES_ECB_encrypt(&a,out);
        unsigned n=size<16 ? size : 16;
        memcpy(data,out,n);
        data+=n; size-=n;
        wipe(&a,sizeof a); wipe(out,16);
    }
    stir();
}
