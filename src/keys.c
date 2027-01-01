// SPDX-License-Identifier: GPL-2.0-or-later
// The key processing of Vial's QMK. It runs the unmodified blocking parts too (macros, tap
// delays): wait_ms() keeps the connection alive and sends queued reports while it waits.
#include "quantum.h"
#include "vial.h"
#include "qmk_settings.h"
#include "raw_hid.h"
#include "mousekey.h"
#include "process_combo.h"
#include "process_tap_dance.h"
#include "process_key_override.h"
#include "process_auto_shift.h"
#include "caps_word.h"
#include "layer_lock.h"
#include "eeconfig.h"
#include "bootloader.h"
#include "chip.h"
#include "settings.h"
#include "flow.h"
#include "ble.h"
bool lights_key(uint16_t code);
void lights_effect(uint8_t effect);

enum { MAX_EDGES=2, DEPTH=16, FN_ROW=5, FN=8 };
static uint32_t now;
static bool busy, reset_wanted;
#pragma clang section bss=""            // the rest is cleared by keyboard_reset()
static uint16_t previous[6], stable[6];
static uint8_t latest[KEY_BYTES], pending[DEPTH][KEY_BYTES], head, count, direction;
static uint16_t media, sent, elapsed, media_elapsed, unlock_quiet;
static uint8_t system_keys, system_sent, mouse[5], mouse_queue[4][5], mouse_count;

// --- time -----------------------------------------------------------------------

void tick_ms(void) { ++now; }
void tick_skip(unsigned ms) { now+=ms; }
uint32_t time_ms(void) { return now; }
uint16_t timer_read(void) { return now; }
uint32_t timer_read32(void) { return now; }
uint16_t timer_elapsed(uint16_t last) { return now-last; }
uint32_t timer_elapsed32(uint32_t last) { return now-last; }
void timer_init(void) {}
void timer_clear(void) {}
static bool pump(void) { return air ? air_pump() : usb_pump(); }
void wait_ms(uint16_t ms) {
    for (uint32_t until=now+ms; (int32_t)(until-now)>0;)
        if (!pump()) { now=until; return; }     // without a computer: do not hang
}
void wait_us(uint16_t us) { (void)us; }

// --- reports ----------------------------------------------------------------------

static void enqueue(const uint8_t *report) {
    if (!memcmp(latest,report,KEY_BYTES)) return;
    uint8_t delta=0;
    for (unsigned i=0; i<KEY_BYTES; ++i) {
        if (report[i] & ~latest[i]) delta|=1;
        if (latest[i] & ~report[i]) delta|=2;
    }
    bool merge=count && direction==delta && delta==2;   // releases of one scan
    direction=delta;
    if (!merge)
        while (count==DEPTH && pump()) {}
    memcpy(latest,report,KEY_BYTES);
    if (!merge && count<DEPTH) ++count;
    memcpy(pending[(head+count-1)%DEPTH],latest,KEY_BYTES);
}
bool host_can_send_nkro(void) { return true; }
void host_nkro_send(report_nkro_t *report) {
    _Static_assert(NKRO_REPORT_BITS>=KEY_BYTES-1, "bitmap too short");
    enqueue(&report->mods);
}
// Used when NKRO is switched off in Vial. The queue always holds the bitmap.
void host_keyboard_send(report_keyboard_t *report) {
    uint8_t state[KEY_BYTES]={report->mods};
    for (unsigned i=0; i<sizeof report->keys; ++i) {
        uint8_t key=report->keys[i];
        if (key && key<8*(KEY_BYTES-1)) state[1+key/8]|=1u<<(key%8);
    }
    enqueue(state);
}
static void encode(uint8_t *out, const uint8_t *state) {
    if (!boot_protocol) { memcpy(out,state,KEY_BYTES); return; }
    memset(out,0,8);
    out[0]=state[0];
    unsigned n=2;
    for (unsigned i=8; i<8*KEY_BYTES; ++i) {
        if (!(state[i/8]>>(i%8)&1)) continue;
        if (n==8) { memset(out+2,1,6); return; }
        out[n++]=i-8;
    }
}
void keyboard_state(uint8_t out[KEY_BYTES]) { encode(out,latest); }
void keyboard_again(void) {
    head=0;
    count=1;
    memcpy(pending[0],latest,KEY_BYTES);
}
bool keyboard_next(uint8_t out[KEY_BYTES]) {
    if (count) {
        encode(out,pending[head]);
        head=(head+1)%DEPTH;
        --count;
    } else if (idle_rate && elapsed>=idle_rate*4) encode(out,latest);
    else return false;
    elapsed=0;
    return true;
}

uint8_t host_keyboard_leds(void) { return leds; }
led_t host_keyboard_led_state(void) { return (led_t){.raw=leds}; }
void led_set(uint8_t value) { (void)value; }
void host_consumer_send(uint16_t usage) {
    while (sent!=media && pump()) {}    // the previous change goes first
    media=usage;
}
void host_system_send(uint16_t usage) {
    while (system_sent!=system_keys && pump()) {}
    system_keys=usage>=0x81 && usage<=0x83 ? 1u<<(usage-0x81) : 0;
}
void host_mouse_send(report_mouse_t *report) {
    uint8_t next[5]={report->buttons,report->x,report->y,report->v,report->h};
    if (!memcmp(next,mouse,5) && !next[1] && !next[2] && !next[3] && !next[4]) return;
    memcpy(mouse,next,5);
    while (mouse_count==4 && pump()) {}
    if (mouse_count==4) --mouse_count;
    memcpy(mouse_queue[mouse_count++],next,5);
}
void extra_state(uint8_t out[2], uint8_t *system) {
    out[0]=media;
    out[1]=media>>8;
    *system=system_keys;
}
unsigned extra_next(uint8_t data[5], unsigned *size) {
    uint8_t system;
    extra_state(data,&system);
    if (system_sent!=system_keys) {
        system_sent=system_keys;
        data[0]=system;
        *size=1;
        return SYSTEM;
    }
    if (sent!=media || (media_idle && media_elapsed>=media_idle*4)) {
        sent=media;
        media_elapsed=0;
        *size=2;
        return MEDIA;
    }
    if (!mouse_count) return NOTHING;
    memcpy(data,mouse_queue[0],5);
    --mouse_count;
    for (unsigned i=0; i<mouse_count; ++i) memcpy(mouse_queue[i],mouse_queue[i+1],5);
    *size=5;
    return MOUSE;
}

// --- switches ------------------------------------------------------------------------

matrix_row_t matrix_get_row(uint8_t row) { return row<6 ? stable[row] : 0; }
bool matrix_is_on(uint8_t row, uint8_t col) { return matrix_get_row(row)>>col&1; }
bool switches_held(void) {
    for (unsigned r=0; r<6; ++r)
        if (stable[r]) return true;
    return false;
}

static void edge(unsigned row, unsigned col) { action_exec(MAKE_KEYEVENT(row,col,(stable[row]>>col)&1)); }

void keyboard_scan(const uint16_t rows[6]) {
    uint16_t changes[6];
    unsigned budget=MAX_EDGES;
    busy=true;
    direction=0;
    if (elapsed<1020) ++elapsed;
    if (media_elapsed<1020) ++media_elapsed;
    // The app polls while it waits for the unlock keys. If it was closed, QMK
    // would ignore every key and request until the next connection.
    if (vial_unlock_in_progress && ++unlock_quiet>=2000) vial_unlock_in_progress=0;
    // Two equal samples count. Changes over the budget wait for the next scan.
    for (unsigned r=0; r<6; ++r) {
        uint16_t found=(stable[r]^rows[r]) & ~(previous[r]^rows[r]);
        changes[r]=0;
        for (unsigned c=0; c<15 && budget && found; ++c)
            if (found&(1u<<c)) { changes[r]|=1u<<c; found&=~(1u<<c); --budget; }
        previous[r]=rows[r];
    }
    for (unsigned r=0; r<6; ++r) stable[r]^=changes[r];
    if (changes[FN_ROW]&1u<<FN) {       // before keys of the same scan
        edge(FN_ROW,FN);
        changes[FN_ROW]&=~(1u<<FN);
    }
    for (unsigned r=0; r<6; ++r)
        for (unsigned c=0; changes[r]; ++c,changes[r]>>=1)
            if (changes[r]&1) edge(r,c);
    action_exec(MAKE_TICK_EVENT);
    direction=0;
    key_override_task();
    tap_dance_task();
    combo_task();
    autoshift_matrix_scan();
    caps_word_task();
    layer_lock_task();
    mousekey_task();
    busy=false;
    if (reset_wanted) keyboard_reset();
}

// --- keymap and layers ---------------------------------------------------------------------

uint16_t keycode_at_keymap_location_raw(uint8_t layer, uint8_t row, uint8_t col) {
    static const uint16_t base[6][15] = {
        {KC_ESC, KC_F1, KC_F2, KC_F3, KC_F4, KC_F5, KC_F6, KC_F7, KC_F8, KC_F9, KC_F10, KC_F11, KC_PSCR, KC_NO, KC_NO},
        {KC_GRV, KC_1, KC_2, KC_3, KC_4, KC_5, KC_6, KC_7, KC_8, KC_9, KC_0, KC_EQL, KC_F12, KC_INS, KC_HOME},
        {KC_TAB, KC_Q, KC_W, KC_E, KC_R, KC_T, KC_Y, KC_U, KC_I, KC_O, KC_MINS, KC_LBRC, KC_BSPC, KC_DEL, KC_END},
        {KC_CAPS, KC_A, KC_S, KC_D, KC_F, KC_G, KC_H, KC_J, KC_K, KC_L, KC_P, KC_QUOT, KC_RBRC, KC_PGDN, KC_PGUP},
        {KC_LSFT, KC_Z, KC_X, KC_C, KC_V, KC_B, KC_N, KC_M, KC_COMM, KC_DOT, KC_SCLN, KC_SLSH, KC_BSLS, KC_LEFT, KC_UP},
        {KC_LCTL, KC_LGUI, KC_LALT, KC_NO, KC_NO, KC_SPC, KC_NO, KC_RALT, MO(1), KC_NO, KC_RCTL, KC_RSFT, KC_ENT, KC_DOWN, KC_RGHT}
    };
    if (row>=6 || col>=15) return KC_NO;
    uint16_t code=base[row][col];
    if (layer>3) return KC_TRNS;
    if (layer&1) {
        switch (code) {
            case KC_W: return KC_UP;
            case KC_A: return KC_LEFT;
            case KC_S: return KC_DOWN;
            case KC_D: return KC_RIGHT;
            case KC_F5: return QK_BACKLIGHT_DOWN;
            case KC_F6: return QK_BACKLIGHT_UP;
            case KC_LEFT: return QK_UNDERGLOW_MODE_NEXT;
            case KC_RGHT: return QK_UNDERGLOW_HUE_UP;
            case KC_1: return QK_KB_2;
            case KC_2: return QK_KB_3;
            case KC_3: return QK_KB_4;
            case KC_4: return QK_KB_8;
            case KC_5: return QK_KB_7;
            case KC_C: return QK_KB_5;
            case KC_B: return QK_KB_6;
            case KC_N: return DF(0);
            case KC_M: return DF(2);
        }
        // The Mac layer has media keys here.
        return layer==3 && code>=KC_F7 && code<=KC_F12 ? code : KC_TRNS;
    }
    if (layer==2)
        switch (code) {
            case MO(1): return MO(3);
            case KC_LGUI: return KC_LALT;
            case KC_LALT: return KC_LGUI;
            case KC_RALT: return KC_RGUI;
            case KC_RCTL: return KC_RALT;
            case KC_PSCR: return LGUI(LSFT(KC_3));
            case KC_INS: return LGUI(LSFT(KC_4));
            case KC_F7: return KC_MPRV;
            case KC_F8: return KC_MPLY;
            case KC_F9: return KC_MNXT;
            case KC_F10: return KC_MUTE;
            case KC_F11: return KC_VOLD;
            case KC_F12: return KC_VOLU;
        }
    return code;
}

// Left and right hand for the Chordal Hold option. The thumb row is exempt.
const char chordal_hold_layout[MATRIX_ROWS][MATRIX_COLS] = {
    {'L','L','L','L','L','L','R','R','R','R','R','R','R','R','R'},
    {'L','L','L','L','L','L','R','R','R','R','R','R','R','R','R'},
    {'L','L','L','L','L','L','R','R','R','R','R','R','R','R','R'},
    {'L','L','L','L','L','L','R','R','R','R','R','R','R','R','R'},
    {'L','L','L','L','L','L','R','R','R','R','R','R','R','R','R'},
    {'*','*','*','*','*','*','*','*','*','*','R','R','R','R','R'}
};

void select_layers(void) {
    Preferences *p=preferences();
    if (!air && configured && p->mac!=mac_layout) {     // remembered for Bluetooth
        p->mac=mac_layout;
        profile_changed();
    }
    default_layer_set((p->host==HOST_AUTO ? mac_layout : p->host==HOST_MAC) ? 4 : 1);
}
// PDF(0) and PDF(2) keep the choice, the "Auto layer" key returns to detection.
void eeconfig_update_default_layer(layer_state_t state) {
    preferences()->host=state==1 ? HOST_WINDOWS : state==4 ? HOST_MAC : HOST_AUTO;
    profile_changed();
}
layer_state_t eeconfig_read_default_layer(void) { return default_layer_state; }

// --- keys of this keyboard ---------------------------------------------------------------

bool process_record_kb(uint16_t code, keyrecord_t *record) {
    Preferences *p=preferences();
    bool pressed=record->event.pressed;
    if (code>=QK_BACKLIGHT_ON && code<=RGB_MODE_TWINKLE) {
        if (pressed) lights_key(code);
        return false;
    }
    if (code>=QK_KB_2 && code<=QK_KB_4) { air_key(code-QK_KB_2,pressed); return false; }
    if (code==QK_KB_8) { air_key(BOLT,pressed); return false; }
    if (code==QK_KB_7) { air_key(RECEIVER,pressed); return false; }
    if (code!=QK_KB_0 && code!=QK_KB_1 && code!=QK_KB_5 && code!=QK_KB_6) return true;
    if (!pressed) return false;
    if (code==QK_KB_6) { lights_battery(); return false; }
    if (code==QK_KB_5) p->lamp=(p->lamp+1)%LAMPS;
    else if (code==QK_KB_0) { p->host=HOST_AUTO; select_layers(); }
    else p->timeout=p->timeout==0 ? 60 : p->timeout==60 ? 255 : 0;
    profile_changed();
    return false;
}

// Vial's lighting tab: backlight 9 and 10, underglow 0x80 to 0x83.
void raw_hid_receive_kb(uint8_t *data, uint8_t length) {
    Preferences *p=preferences();
    uint8_t *v=data+2, *field=0;
    (void)length;
    if (data[0]==id_lighting_save) return;
    switch (data[1]) {
        case 0x09: field=&p->brightness; break;
        case 0x0a: field=&p->breathing; break;
        case 0x80: field=&p->value; break;
        case 0x81: field=&p->effect; break;
        case 0x82: field=&p->speed; break;
        case 0x83: field=&p->hue; break;
    }
    if (field && data[0]==id_lighting_get_value) {
        v[0]=field[0];
        if (field==&p->hue) v[1]=p->saturation;
    } else if (field && data[0]==id_lighting_set_value) {
        if (field==&p->effect) lights_effect(v[0]);
        else field[0]=v[0];
        if (field==&p->hue) p->saturation=v[1];
        profile_changed();
    } else data[0]=id_unhandled;
}

// The tools ask with 08 00 and set with 07 00, then a number. Everything else is Vial.
void vendor_request(uint8_t data[32]) {
    _Static_assert(sizeof memory.after<=29,"Vial report");
    Preferences *p=preferences();
    unsigned what=data[0]<<16|data[1]<<8|data[2];
    if (data[0]==0x0b && data[1]=='F' && data[2]=='8' && data[3]=='4') {
        if (data[4]) { memory.format=0; settings_write(0,0); }  // for good: the stock wants its place empty
        loader_enter();
    }
    switch (what) {
        case 0x080042:                  // state
            data[3]=power_percent();
            data[4]=!power_cable() ? 0 : power_full() ? 2 : 1;
            data[5]=power_raw();
            data[6]=power_raw()>>8;
            data[7]=power_lever();
            data[9]=default_layer_state==4 ? 2 : 0;
            data[10]=profile_saved();
            data[11]=profile_blank();
            data[12]=memory_kept();
            data[13]=memory.before[0];
            data[14]=memory.before[1];
            break;
        case 0x080045: data[3]=p->timeout; data[4]=p->host; data[5]=p->lamp; data[6]=p->strip; break;
        case 0x070045:
            p->timeout=data[3];
            if (data[4]<HOSTS) p->host=data[4];
            if (data[5]<LAMPS) p->lamp=data[5];
            p->strip=data[6]&1;
            select_layers();
            profile_changed();
            break;
        case 0x07004b:                  // the key shared with the USB receiver, 0: none, 2: and use it
            memcpy(memory.receiver,data+4,16);
            if (data[3]==2) { memory.slot=RECEIVER; memory.bolt.selected=false; }
            if (data[3]) memory.paired|=1u<<RECEIVER;
            else {
                memory.paired&=~(1u<<RECEIVER);
                if (memory.slot==RECEIVER) memory.slot=0;
            }
            memory_save();
            memset(data+4,0,16);
            break;
        case 0x08004b: data[3]=receiver_known(); data[4]=memory.slot; break;
        case 0x08004c:
            data[3]=memory.bolt.generation; data[4]=BOLT;
            memcpy(data+5,memory.base,4); data[8]|=0xc0;
            data[9]=memory.bolt.paired; data[10]=air_slot();
            memcpy(data+11,&memory.session,sizeof memory.session);
            break;
        case 0x08004f: memcpy(data+3,&memory.after,sizeof memory.after); break;
        case 0x08004a: memcpy(data+3,box_last(),28); break;             // black box
        case 0x080047: memcpy(data+3,&memory.report,sizeof memory.report); break;   // the last time on air
        case 0x080049:                  // 14 voltages from data[3]
            for (unsigned i=0; i<14 && data[3]+i<QUARTERS; ++i) memcpy(data+4+2*i,&memory.voltage[data[3]+i],2);
            break;
#ifdef FLOW_TRIAL
        case 0x070047: power_rest(); air_begin(); return;       // as after the USB fell asleep
#endif
        case 0x07004c:
            // 84: the first receiver, 85: instead of the known one, 86: try the known one
            if (power_cable() && (data[3]==0x85 || (data[3]==0x86 && memory.bolt.paired) || (data[3]==0x84 && !memory.bolt.paired))) {
                power_rest();
                air_enroll(data[3]==0x86);
                return;
            }
            break;
        default: {
            if (data[0]==id_vial_prefix && (data[1]==vial_unlock_start || data[1]==vial_unlock_poll)) unlock_quiet=0;
            bool defaults=(data[0]==id_vial_prefix && data[1]==vial_qmk_settings_reset) ||
                          data[0]==id_dynamic_keymap_reset || data[0]==id_eeprom_reset;
            raw_hid_receive(data,32);
            if (defaults) profile_nkro();
            return;
        }
    }
    raw_hid_send(data,32);
}

void bootloader_jump(void) { loader_enter(); }
void mcu_reset(void) { restart(); }
void eeconfig_init(void) { profile_reset(); }
void eeconfig_disable(void) { profile_reset(); }
void eeconfig_update_handedness(bool value) { (void)value; }    // not a split keyboard

// --- start and reconnect -----------------------------------------------------------------

void keyboard_check(bool down) { if (down) register_code(KC_F18); else unregister_code(KC_F18); }
void keyboard_reset(void) {
    extern uint8_t _qzero[], _end[], _qdata[], _data_end[], _qload[];
    if (busy) { reset_wanted=true; return; }    // called from inside a macro
    air_cancel_key();
    reset_wanted=false;
    memset(_qzero,0,_end-_qzero);
    memcpy(_qdata,_qload,_data_end-_qdata);
    eeconfig_read_keymap(&keymap_config);
    vial_unlocked=profile_blank();      // right after an installation the tools may restore macros
    select_layers();
    qmk_settings_init();
    via_init();
    vial_init();
}
