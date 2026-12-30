// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "aes.h"
#if defined(__ELF__)
#pragma clang section bss=".bss.device" data=".data.device"
#endif
typedef struct { struct AES_ctx aes; uint8_t iv[8]; } Cipher;
void cipher_start(Cipher *, const uint8_t ltk[16], const uint8_t skd[16], const uint8_t iv[8]); // as on air
// data holds size bytes and room for 4 more. first is the header without NESN, SN and MD.
void cipher_seal(const Cipher *, uint32_t count, bool central, uint8_t first, uint8_t *data, unsigned size);
bool cipher_open(const Cipher *, uint32_t count, bool central, uint8_t first, uint8_t *data, unsigned size); // size without the MIC
void cmac(const uint8_t key[16], const uint8_t *data, unsigned size, uint8_t out[16]);

bool random_ready(void);                // collects noise until there is enough of it
void random_bytes(uint8_t *data, unsigned size);
