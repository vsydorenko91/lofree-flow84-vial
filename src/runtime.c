// SPDX-License-Identifier: MIT
// What the compiler expects from a C library. No libgcc is linked.
#include <stdint.h>
#include <string.h>

// ARM7TDMI faults or rotates on unaligned words, so the word loop runs only
// when both pointers share their alignment.
typedef uint32_t __attribute__((may_alias)) word;

__attribute__((used)) void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d=dst;
    const unsigned char *s=src;
    if (!(((uintptr_t)d^(uintptr_t)s)&3)) {
        while (n && ((uintptr_t)d&3)) { *d++=*s++; --n; }
        while (n>=4) { *(word *)d=*(const word *)s; d+=4; s+=4; n-=4; }
    }
    while (n--) *d++=*s++;
    return dst;
}
// Both directions. Overlapping moves are short here.
__attribute__((used)) void *memmove(void *dst, const void *src, size_t n) {
    unsigned char *d=dst;
    const unsigned char *s=src;
    if (d<=s) while (n--) *d++=*s++;
    else while (n--) d[n]=s[n];
    return dst;
}
__attribute__((used)) void *memset(void *dst, int value, size_t n) {
    unsigned char *d=dst;
    uint32_t v=(unsigned char)value;
    v|=v<<8;
    v|=v<<16;
    while (n && ((uintptr_t)d&3)) { *d++=value; --n; }
    while (n>=4) { *(word *)d=v; d+=4; n-=4; }
    while (n--) *d++=value;
    return dst;
}
__attribute__((used)) int memcmp(const void *left, const void *right, size_t n) {
    const unsigned char *a=left, *b=right;
    if (!(((uintptr_t)a^(uintptr_t)b)&3)) {
        while (n && ((uintptr_t)a&3)) { if (*a!=*b) return *a-*b; ++a; ++b; --n; }
        while (n>=4 && *(const word *)a==*(const word *)b) { a+=4; b+=4; n-=4; }
    }
    for (; n--; ++a, ++b) if (*a!=*b) return *a-*b;
    return 0;
}
__attribute__((used)) void __aeabi_memclr(void *dst, size_t n) { memset(dst,0,n); }
__attribute__((used)) void __aeabi_memclr4(void *dst, size_t n) { memset(dst,0,n); }
__attribute__((used)) void __aeabi_memcpy4(void *dst, const void *src, size_t n) { memcpy(dst,src,n); }
__attribute__((used)) void __aeabi_memcpy(void *dst, const void *src, size_t n) { memcpy(dst,src,n); }
__attribute__((used)) void __aeabi_memmove(void *dst, const void *src, size_t n) { memmove(dst,src,n); }

// The core has no divide instruction.
#define KEEP __attribute__((used,noinline))
typedef struct { unsigned quotient, remainder; } Pair;
static __attribute__((noinline)) unsigned divide(unsigned n, unsigned d, unsigned *rest) {
    unsigned q=0, r=0;
    if (!d) { *rest=n; return 0; }
    for (int bit=31; bit>=0; --bit) {
        unsigned carry=r>>31;
        r=r<<1 | (n>>bit&1);
        q<<=1;
        if (carry || r>=d) { r-=d; q|=1; }
    }
    *rest=r;
    return q;
}
KEEP unsigned __aeabi_uidiv(unsigned n, unsigned d) { unsigned r; return divide(n,d,&r); }
KEEP int __aeabi_idiv(int n, int d) {
    unsigned r, q=divide(n<0 ? -(unsigned)n : n,d<0 ? -(unsigned)d : d,&r);
    return (n<0)!=(d<0) ? -(int)q : (int)q;
}
// The remainder is returned in r1.
KEEP uint64_t __aeabi_uidivmod(unsigned n, unsigned d) {
    unsigned r, q=divide(n,d,&r);
    return q | (uint64_t)r<<32;
}
KEEP uint64_t __aeabi_idivmod(int n, int d) {
    unsigned r, q=divide(n<0 ? -(unsigned)n : n,d<0 ? -(unsigned)d : d,&r);
    if ((n<0)!=(d<0)) q=-q;
    if (n<0) r=-r;
    return q | (uint64_t)r<<32;
}
