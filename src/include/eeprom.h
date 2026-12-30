#pragma once
// Four bytes for via.c, see nv.c. Everything else uses the nvm_* interface.
#include <stdint.h>
#define TOTAL_EEPROM_BYTE_COUNT 8192
uint8_t eeprom_read_byte(const uint8_t *address);
void eeprom_update_byte(uint8_t *address, uint8_t value);
