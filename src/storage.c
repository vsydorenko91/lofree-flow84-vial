// SPDX-License-Identifier: GPL-2.0-or-later
// Everything Vial can edit and what Bluetooth remembers, and their storage in the last
// 32 KB of flash. That block stays writable, while the chip protects loader and program.
//   0x20000  profile, two copies of 8 KB in turn
//   0x24000  memory of Bluetooth, one 512-byte sector after the other
// An update erases all this. Before it a copy of the memory goes to the settings of the chip.
#include "quantum.h"
#include "vial.h"
#include "qmk_settings.h"
#include "dynamic_keymap.h"
#include "nvm_dynamic_keymap.h"
#include "chip.h"
#include "settings.h"
#include "flow.h"

// --- the profile ------------------------------------------------------------

typedef struct {
    uint16_t map[DYNAMIC_KEYMAP_LAYER_COUNT][MATRIX_ROWS][MATRIX_COLS];
    vial_tap_dance_entry_t dance[VIAL_TAP_DANCE_ENTRIES];
    vial_combo_entry_t combo[VIAL_COMBO_ENTRIES];
    vial_key_override_entry_t override[VIAL_KEY_OVERRIDE_ENTRIES];
    vial_alt_repeat_key_entry_t repeat[VIAL_ALT_REPEAT_KEY_ENTRIES];
    uint8_t settings[sizeof(qmk_settings_t)];
    uint8_t ee[4];
    uint32_t keymap_config;
    Preferences prefs;
    uint8_t macros[FLOW_MACRO_BYTES];
} Image;
_Static_assert(sizeof(Image)%4==0, "whole words");
static union { Image v; uint32_t word[sizeof(Image)/4]; } nv;


enum { SETTLE_MS=1500 };
static enum { IDLE, ERASING, WRITING } phase;
static bool dirty, blank;
static uint8_t slot;
static uint16_t quiet, position;
static uint32_t sequence, crc;

Preferences *preferences(void) { return &nv.v.prefs; }
bool profile_saved(void) { return !dirty && phase==IDLE; }
bool profile_blank(void) { return blank; }
void profile_changed(void) { dirty=true; quiet=0; }
static void store(void *to, const void *from, unsigned n) {
    if (!memcmp(to,from,n)) return;
    memcpy(to,from,n);
    profile_changed();
}

// Header: format, sequence, CRC. The commit word is written last.
enum { FORMAT=0x56464c03, COMMIT=0x600dda7a, HEADER=3, WORDS=sizeof(Image)/4, SIZE=0x2000 };
#define AT(n) ((const uint32_t *)(STORE+(n)*SIZE))
_Static_assert((HEADER+WORDS+1)*4<=SIZE, "slot size");

static uint32_t update(uint32_t value, uint32_t word) {
    value^=word;
    for (unsigned bit=0; bit<32; ++bit) value=(value>>1)^((0u-(value&1))&0xedb88320u);
    return value;
}
static uint32_t check(uint32_t value, const uint32_t *p, unsigned words) {
    while (words--) value=update(value,*p++);
    watchdog_feed();
    return value;
}
static bool valid(unsigned n) {
    const uint32_t *p=AT(n);
    return p[0]==FORMAT && p[HEADER+WORDS]==COMMIT && p[2]==check(update(~0u,p[1]),p+HEADER,WORDS);
}

// Vial's reset of the QMK settings switches N-key rollover off. Here it is the default.
void profile_nkro(void) {
    keymap_config.nkro=1;
    eeconfig_update_keymap(&keymap_config);
}
void profile_reset(void) {
    memset(&nv,0,sizeof nv);
    nv.v.prefs=(Preferences){.brightness=128,.timeout=60,.effect=1,.last_effect=1,.speed=128,.value=255};
    eeconfig_init_via();
    profile_nkro();
}
void profile_load(void) {
    bool ok[2]={valid(0),valid(1)};
    blank=!ok[0] && !ok[1];
    if (blank) profile_reset();
    else {
        slot=ok[1] && (!ok[0] || (int32_t)(AT(1)[1]-AT(0)[1])>0);
        sequence=AT(slot)[1];
        memcpy(&nv,AT(slot)+HEADER,sizeof nv);
    }
    dirty=false;
}

// One sector or 16 words at a time, so typing goes on while the new copy is
// written. The old copy stays valid until the new one is complete.
void profile_step(void) {
    if (phase==IDLE) {
        if (!dirty) return;
        if (switches_held()) { quiet=0; return; }
        if (++quiet<SETTLE_MS) return;
        dirty=false;
        slot^=1;
        position=0;
        phase=ERASING;
    }
    uint32_t base=STORE+slot*SIZE;
    bool ok=true;
    if (phase==ERASING) {
        ok=store_erase(base+position);
        position+=SECTOR;
        if (position>=(HEADER+WORDS+1)*4) {
            position=0;
            crc=update(~0u,sequence+1);
            phase=WRITING;
        }
    } else {
        for (unsigned i=0; ok && i<16 && position<WORDS; ++i,++position) {
            uint32_t word=nv.word[position];
            ok=store_program(base+4*(HEADER+position),word);
            crc=update(crc,word);
        }
        if (ok && position==WORDS) {
            ok=store_program(base,FORMAT) && store_program(base+4,sequence+1) &&
               store_program(base+8,crc) && store_program(base+4*(HEADER+WORDS),COMMIT);
            if (ok) { ++sequence; blank=false; phase=IDLE; }
        }
    }
    if (!ok) {                          // keep the previous copy and try again later
        slot^=1;
        phase=IDLE;
        profile_changed();
    }
}

// --- the memory of Bluetooth ------------------------------------------------

Memory memory;
static uint8_t place;                   // sector of the newest copy
enum { KEPT=0x464c4d31, RING=0x24000, PLACES=(STORE_END-SECTOR-RING)/SECTOR };  // the last one cannot be written
_Static_assert(sizeof(Memory)<=SECTOR && sizeof(Memory)%4==0, "one sector");

#define BOLT_VERSION 0x32544c42u         // 1 had other report formats: pair again
static uint32_t bolt_crc(const Memory *m) {
    return check(m->check,(const uint32_t *)&m->bolt,offsetof(Memory,bolt.crc)/4- offsetof(Memory,bolt)/4);
}
static bool good(const Memory *m) {
    return m->slot<=RECEIVER && m->format==KEPT && m->check==check(~0u,(const uint32_t *)m,offsetof(Memory,check)/4);
}
bool memory_kept(void) {
    Memory copy;
    settings_read(&copy,sizeof copy);
    return good(&copy);
}
void memory_load(void) {
    settings_read(&memory,sizeof memory);
    bool found=good(&memory);
    for (unsigned i=0; i<PLACES; ++i) {
        const Memory *m=(const Memory *)(RING+i*SECTOR);
        if (!good(m) || (found && (int32_t)(m->sequence-memory.sequence)<0)) continue;
        memory=*m;
        found=true;
        place=i;
    }
    if (!found) { memset(&memory,0,sizeof memory); memory.report.why=EMPTY; }
    if (memory.bolt.version!=BOLT_VERSION || memory.bolt.crc!=bolt_crc(&memory)) {
        // The receiver may remember the old address with the old formats, so it is not used again.
        uint8_t next=memory.bolt.version==BOLT_VERSION-0x1000000u ? memory.bolt.generation+1 : 0;
        memset(&memory.bolt,0,sizeof memory.bolt);
        memory.bolt.generation=next;
    }
    if (memory.running) ++memory.report.restarts;       // nobody ended the last time on air
    memory.running=false;
}
void memory_save(void) {
    memory.format=KEPT;
    ++memory.sequence;
    memory.check=check(~0u,(const uint32_t *)&memory,offsetof(Memory,check)/4);
    memory.bolt.version=BOLT_VERSION;
    memory.bolt.crc=bolt_crc(&memory);
    for (unsigned tries=0; tries<3; ++tries) {
        place=(place+1)%PLACES;
        uint32_t base=RING+place*SECTOR;
        bool ok=store_erase(base);
        for (unsigned i=0; ok && i<sizeof memory/4; ++i)
            if (i!=offsetof(Memory,check)/4) ok=store_program(base+4*i,((const uint32_t *)&memory)[i]);
        if (ok) ok=store_program(base+offsetof(Memory,check),memory.check);
        if (ok) return;
    }
}
void memory_keep(void) {
    if (memory.format!=KEPT) return;
    memory.running=false;               // this end is planned
    memory_save();
    for (unsigned tries=0; tries<3 && !settings_write(&memory,sizeof memory); ++tries) {}
}

// --- storage interface of the QMK core --------------------------------------

uint8_t eeprom_read_byte(const uint8_t *address) { return nv.v.ee[(uintptr_t)address&3]; }
void eeprom_update_byte(uint8_t *address, uint8_t value) { store(&nv.v.ee[(uintptr_t)address&3],&value,1); }

static bool inside(unsigned l, unsigned r, unsigned c) {
    return l<DYNAMIC_KEYMAP_LAYER_COUNT && r<MATRIX_ROWS && c<MATRIX_COLS;
}
uint16_t nvm_dynamic_keymap_read_keycode(uint8_t l, uint8_t r, uint8_t c) {
    return inside(l,r,c) ? nv.v.map[l][r][c] : KC_NO;
}
void nvm_dynamic_keymap_update_keycode(uint8_t l, uint8_t r, uint8_t c, uint16_t code) {
    // Vial's own rule: the loader key needs an unlocked keyboard.
    if (code==QK_BOOT && !vial_unlocked) return;
    if (inside(l,r,c)) store(&nv.v.map[l][r][c],&code,2);
}
void nvm_dynamic_keymap_erase(void) {}
void nvm_dynamic_keymap_macro_erase(void) {}
void nvm_dynamic_keymap_read_buffer(uint32_t offset, uint32_t size, uint8_t *data) {
    for (; size--; ++offset,++data) {
        uint16_t code=offset<sizeof nv.v.map ? (&nv.v.map[0][0][0])[offset/2] : 0;
        *data=offset&1 ? code : code>>8;
    }
}
void nvm_dynamic_keymap_update_buffer(uint32_t offset, uint32_t size, uint8_t *data) {
    for (; size>=2 && !(offset&1) && offset<sizeof nv.v.map; offset+=2,size-=2,data+=2) {
        uint16_t code=data[0]<<8 | data[1];
        if (code!=QK_BOOT || vial_unlocked) store(&(&nv.v.map[0][0][0])[offset/2],&code,2);
    }
}
uint32_t nvm_dynamic_keymap_macro_size(void) { return sizeof nv.v.macros; }
void nvm_dynamic_keymap_macro_read_buffer(uint32_t offset, uint32_t size, uint8_t *data) {
    for (; size--; ++offset) *data++=offset<sizeof nv.v.macros ? nv.v.macros[offset] : 0;
}
void nvm_dynamic_keymap_macro_update_buffer(uint32_t offset, uint32_t size, uint8_t *data) {
    if (offset<=sizeof nv.v.macros && size<=sizeof nv.v.macros-offset) store(nv.v.macros+offset,data,size);
}
void nvm_dynamic_keymap_macro_reset(void) {
    memset(nv.v.macros,0,sizeof nv.v.macros);
    profile_changed();
}
uint8_t nvm_dynamic_keymap_get_qmk_settings(uint16_t offset) {
    return offset<sizeof nv.v.settings ? nv.v.settings[offset] : 0;
}
void nvm_dynamic_keymap_set_qmk_settings(uint16_t offset, uint8_t value) {
    if (offset<sizeof nv.v.settings) store(nv.v.settings+offset,&value,1);
}
#define ENTRIES(name,type,field) \
    int nvm_dynamic_keymap_get_##name(uint8_t i, type *entry) { \
        if (i>=sizeof nv.v.field/sizeof nv.v.field[0]) return -1; \
        memcpy(entry,&nv.v.field[i],sizeof *entry); \
        return 0; \
    } \
    int nvm_dynamic_keymap_set_##name(uint8_t i, const type *entry) { \
        if (i>=sizeof nv.v.field/sizeof nv.v.field[0]) return -1; \
        store(&nv.v.field[i],entry,sizeof *entry); \
        return 0; \
    }
ENTRIES(tap_dance,vial_tap_dance_entry_t,dance)
ENTRIES(combo,vial_combo_entry_t,combo)
ENTRIES(key_override,vial_key_override_entry_t,override)
ENTRIES(alt_repeat_key,vial_alt_repeat_key_entry_t,repeat)

void eeconfig_update_keymap(const keymap_config_t *config) {
    uint32_t raw=config->raw;
    store(&nv.v.keymap_config,&raw,4);
}
void eeconfig_read_keymap(keymap_config_t *config) { config->raw=nv.v.keymap_config; }
