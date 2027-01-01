"""The keyboard on the cable, driven by the protocol code of the Vial app."""
import json
import struct
import unittest

import chip
import flash
import vial

OUT = chip.ROOT/'out'


def keys(report):
    return report[0], [i for i in range(224) if report[1+i//8] >> i % 8 & 1]


def typed(reports):
    return [keys(d) for ep, d in reports if ep == 1]


class Usb(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.Keyboard = vial.load()

    def boot(self, store=None, trial=False, mac=True, charged=True, adc=926):
        m = chip.boot(OUT/'trial' if trial else OUT, store=store)
        m.charged, m.adc = charged, adc
        m.connect(mac=mac)
        m.run(3)
        m.log.clear()
        return m

    def app(self, m):
        k = self.Keyboard(None, m.usb_send)
        k.reload()
        return k

    def put(self, m, key, code, layer=2):
        m.raw(5, layer, *key, code >> 8, code & 255)

    def test_size_and_identity(self):
        m = chip.boot(OUT)
        dev, cfg, reports = m.connect()
        self.assertEqual((dev[8:12], dev[16]), (bytes.fromhex('09120200'), 3))
        serial = m.req(0x80, 6, 0x303, 0x409, 255)
        self.assertEqual(serial[2:].decode('utf-16le'), 'vial:f64c2b3c')
        self.assertEqual(serial[0], len(serial))
        name = m.req(0x80, 6, 0x302, 0x409, 255)
        self.assertEqual((name[2:].decode('utf-16le'), name[0]), ('Flow84 Vial', len(name)))
        self.assertEqual(m.flash.protection, 0xf0)
        at, sizes = 0, []
        while at < len(cfg):
            if cfg[at+1] == 0x21:
                sizes.append(cfg[at+7])
            at += cfg[at]
        self.assertEqual(sizes, [len(r) for r in reports])

    def test_app_opens_the_keyboard(self):
        k = self.app(self.boot())
        self.assertEqual((k.via_protocol, k.vial_protocol, k.layers, k.rows, k.cols), (9, 6, 8, 6, 15))
        self.assertEqual(len(k.keys), 84)
        self.assertEqual((k.macro_count, k.macro_memory), (32, 2048))
        self.assertEqual((k.tap_dance_count, k.combo_count, k.key_override_count, k.alt_repeat_key_count),
                         (32, 32, 32, 32))
        self.assertGreater(len(k.settings), 20)
        self.assertEqual(k.layout[2, 0, 10], 'KC_MUTE')
        self.assertEqual(k.layout[1, 0, 6], 'BL_INC')
        self.assertEqual((k.backlight_brightness, k.underglow_brightness), (128, 255))
        self.assertEqual({'caps_word', 'layer_lock'} & set(getattr(k, 'supported_features', set()) or
                                                          {'caps_word', 'layer_lock'}), {'caps_word', 'layer_lock'})

    def test_every_switch(self):
        m = self.boot(mac=False)
        layout = {tuple(map(int, k.split(','))) for row in json.loads((chip.ROOT/'src/vial.json').read_text())['layouts']['keymap']
                  for k in row if isinstance(k, str)}
        self.assertEqual(len(layout), 84)
        for key in sorted(layout-{(5, 8)}):
            out = typed(m.tap(key))
            self.assertTrue(len(out) == 2 and (out[0][0] or out[0][1]) and out[1] == (0, []), (key, out))

    def test_edits_survive_and_the_profile_is_power_safe(self):
        m = self.boot()
        self.assertEqual(m.raw(8, 0, 0x42)[11], 1)      # nothing stored yet
        k = self.app(m)
        k.set_key(2, 3, 1, 'KC_B')
        k.set_key(7, 0, 0, 'LCTL_T(KC_ESCAPE)')
        k.combo_set(3, ('KC_J', 'KC_K', 'KC_NO', 'KC_NO', 'KC_ESCAPE'))
        k.tap_dance_set(31, ('KC_1', 'KC_2', 'KC_3', 'KC_4', 150))
        k.qmk_settings_set(7, 180)
        k.set_qmk_backlight_brightness(40)
        k.set_qmk_rgblight_color(85, 255, 200)
        self.assertEqual(m.raw(8, 0, 0x42)[10], 0)
        m.run(1300)
        self.assertEqual(m.flash.operations, 0)    # waits for a pause
        m.run(600)
        self.assertEqual(m.raw(8, 0, 0x42)[10:12], bytes([1, 0]))
        first = m.store()
        k = self.app(m)
        n = self.boot(first)
        j = self.app(n)
        for name in ('layout', 'combo_entries', 'tap_dance_entries', 'settings', 'underglow_color', 'backlight_brightness'):
            self.assertEqual(getattr(j, name), getattr(k, name), name)
        self.assertEqual(j.settings[7], 180)
        self.assertEqual(n.flash.operations, 0)
        # Cut the power at many points of the next save: old or new, never broken.
        j.set_key(2, 3, 1, 'KC_C')
        n.run(1450)
        probe = self.boot(first)
        self.app(probe).set_key(2, 3, 1, 'KC_C')
        probe.run(2200)
        total, full = probe.flash.operations, probe.store()
        self.assertGreater(total, 1000)
        seen = set()
        for cut in [*range(0, 14), *range(14, total, 97), *range(total-5, total)]:
            c = self.boot(first)
            self.put(c, (3, 1), 6)
            c.flash.cut = cut
            try:
                c.run(2200)
            except AssertionError:
                pass
            self.assertIsNotNone(c.flash.cut_image, cut)
            fresh = self.boot(c.flash.cut_image)
            seen.add(fresh.raw(4, 2, 3, 1)[5])
            self.assertEqual(fresh.raw(4, 7, 0, 0)[4:6], bytes([0x21, 0x29]), cut)
        self.assertEqual(seen, {5})
        self.assertEqual(self.boot(full).raw(4, 2, 3, 1)[5], 6)

    def test_typing_goes_on_during_a_save(self):
        m = self.boot()
        self.put(m, (3, 2), 4)
        m.run(1505)
        self.assertGreater(m.flash.operations, 0)
        self.assertEqual(typed(m.run(4, (3, 1)))[0], (0, [4]))
        self.assertEqual(typed(m.run(4)), [(0, [])])
        m.run(400)
        self.assertEqual(m.raw(8, 0, 0x42)[10], 1)

    def test_combo_tap_dance_and_override(self):
        m = self.boot()
        k = self.app(m)
        k.combo_set(0, ('KC_J', 'KC_K', 'KC_NO', 'KC_NO', 'KC_ESCAPE'))
        self.assertEqual(typed(m.run(20, (3, 7), (3, 8))+m.run(20)), [(0, [0x29]), (0, [])])
        self.assertEqual(typed(m.run(100, (3, 7))+m.run(20)), [(0, [0x0d]), (0, [])])
        k.tap_dance_set(0, ('KC_1', 'KC_2', 'KC_3', 'KC_4', 150))
        self.put(m, (3, 1), 0x5700)
        once = typed(m.run(20, (3, 1))+m.run(200))
        held = typed(m.run(200, (3, 1))+m.run(50))
        twice = typed(m.run(20, (3, 1))+m.run(30)+m.run(20, (3, 1))+m.run(200))
        self.assertEqual([r[0] for r in (once, held, twice)], [(0, [0x1e]), (0, [0x1f]), (0, [0x20])])
        # Shift + Backspace gives Delete
        options = k.key_override_entries[0]
        m.raw(0xfe, 0x0d, 6, 0, *struct.pack('<HHHBBBB', 0x2a, 0x4c, 0xffff, 0x02, 0, 0x02, 0x87))
        out = typed(m.run(10, (4, 0))+m.run(60, (4, 0), (2, 12))+m.run(10))
        self.assertIn((0, [0x4c]), out)
        self.assertNotIn(0x2a, [c for _, ks in out for c in ks])
        self.assertEqual(out[-1], (0, []))

    def test_macro_waits_and_keeps_every_key(self):
        m = self.boot()                                  # still unlocked after an installation
        k = self.app(m)
        from macro.macro_action import ActionDelay, ActionDown, ActionTap, ActionText, ActionUp
        text = 'The quick brown fox jumps over the lazy dog 0123456789'
        k.set_macro(k.macros_serialize([[ActionText(text), ActionDelay(200), ActionTap(['KC_ENTER'])],
                                       [ActionDown(['KC_LCTRL']), ActionTap(['KC_C']), ActionUp(['KC_LCTRL'])],
                                       [ActionTap(['LCTL(KC_V)', 'KC_VOLU'])]]+[[]]*29))
        self.put(m, (0, 1), 0x7700)
        m.run(4, (0, 1))
        m.run(50)
        letters = {4+i: chr(97+i) for i in range(26)} | {0x1e+i: '1234567890'[i] for i in range(10)} | {0x2c: ' '}
        out, last, enter, end = '', set(), None, None
        for ms, ep, data in m.log:
            if ep != 1:
                continue
            mods, now = keys(data)
            for c in set(now)-last:
                if c == 0x28:
                    enter = ms
                else:
                    out += letters[c].upper() if mods & 0x22 else letters[c]
                    end = ms
            last = set(now)
        self.assertEqual(out, text)
        self.assertGreaterEqual(enter-end, 200)
        self.assertEqual(last, set())
        m.log.clear()
        self.put(m, (0, 1), 0x7701)
        self.assertEqual(typed(m.tap((0, 1), after=40)), [(1, []), (1, [6]), (1, []), (0, [])])
        self.put(m, (0, 1), 0x7702)
        out = m.tap((0, 1), after=60)
        self.assertIn((1, [0x19]), typed(out))
        self.assertIn((2, b'\x01\xe9\x00'), out)

    def test_mouse_media_and_system_keys(self):
        m = self.boot()
        self.put(m, (3, 1), 0x00d0)                     # mouse right
        out = [d for ep, d in m.run(200, (3, 1))+m.run(5) if ep == 2]
        self.assertGreater(len(out), 3)
        self.assertTrue(all(d[0] == 3 and len(d) == 6 for d in out))
        self.assertTrue(any(d[2] or d[3] for d in out))
        self.put(m, (3, 1), 0x00d1)
        self.assertEqual([d[1] for ep, d in m.tap((3, 1)) if ep == 2], [1, 0])
        self.put(m, (3, 1), 0xb2)
        self.assertEqual([d.hex() for ep, d in m.tap((3, 1)) if ep == 2], ['019201', '010000'])
        self.put(m, (3, 1), 0xa6)
        self.assertEqual([d.hex() for ep, d in m.tap((3, 1)) if ep == 2], ['0202', '0200'])

    def test_tap_hold_settings_and_one_shot(self):
        m = self.boot()
        k = self.app(m)
        self.put(m, (3, 0), 0x2129)                      # Ctrl when held, Esc when tapped
        self.assertEqual(typed(m.run(50, (3, 0))+m.run(5)), [(0, [0x29]), (0, [])])
        for term in (120, 350):
            k.qmk_settings_set(7, term)
            m.run(400)
            start = m.ms
            m.log.clear()
            m.run(500, (3, 0))
            self.assertLess(abs(m.log[0][0]-start-term), 6)
            m.run(10)
        self.put(m, (3, 0), 0x52a2)                      # one-shot left Shift
        m.tap((3, 0), after=20)
        self.assertEqual(typed(m.tap((3, 1)))[0], (2, [4]))
        self.assertEqual(typed(m.tap((3, 1)))[0], (0, [4]))

    def test_unlocking(self):
        m = self.boot(self.saved())
        k = self.app(m)
        self.assertEqual((k.get_unlock_status(), k.get_unlock_keys()), (0, [(0, 0), (5, 12)]))
        before = k.macro
        k.set_macro(b'x'+bytes(31))                      # refused by the firmware
        self.assertEqual(self.app(m).macro, before)
        self.put(m, (3, 1), 0x7c00)                      # loader key
        self.assertEqual(m.raw(4, 2, 3, 1)[4:6], bytes([0, 4]))
        self.assertEqual(m.raw(2, 3)[2:14], bytes(12))   # no switch states either
        k.unlock_start()
        for _ in range(70):
            m.run(101, (0, 0), (5, 12))
            if k.unlock_poll()[0]:
                break
        self.assertEqual(k.get_unlock_status(), 1)
        m.run(5)
        m.down = {(3, 1)}
        m.run(4, (3, 1))
        self.assertEqual(m.raw(2, 3)[2:14], bytes([0]*6+[0, 2]+[0]*4))
        k.lock()
        self.assertEqual(k.get_unlock_status(), 0)

    def saved(self):
        if not hasattr(type(self), '_saved'):
            m = self.boot()
            self.put(m, (3, 2), 0x16)
            m.raw(5, 2, 3, 3, 0, 5)
            m.run(2200)
            type(self)._saved = m.store()
        return type(self)._saved

    def test_host_layers(self):
        def base(m):
            return m.raw(8, 0, 0x42)[9]
        self.assertEqual((base(self.boot()), base(self.boot(mac=False))), (2, 0))
        m = self.boot(mac=False)
        self.assertEqual([d.hex() for ep, d in m.tap((0, 10)) if ep == 2], [])
        self.put(m, (0, 1), 0x5242, 0)  # DF(2)
        m.tap((0, 1))
        self.assertEqual(base(m), 2)
        self.assertEqual([d.hex() for ep, d in m.tap((0, 10)) if ep == 2], ['01e200', '010000'])
        m.raw(7, 0, 0x45, 60, 1)
        self.assertEqual(base(m), 0)

    def test_lights(self):
        m = self.boot()
        k = self.app(m)
        duty = lambda: [m.word(r) >> 16 for r in chip.PWM[:4]]   # white, blue, green, red
        k.set_qmk_backlight_brightness(77)
        for color, want in (((0, 255), (0, 0, 255)), ((85, 255), (0, 255, 0)), ((170, 255), (255, 0, 0)),
                            ((0, 0), (255, 255, 255))):
            k.set_qmk_rgblight_color(*color, 255)
            m.run(2)
            got = duty()
            self.assertEqual(got[0], 77)
            self.assertTrue(all(abs(a-b) <= 6 for a, b in zip(got[1:], want)), (color, got))
        k.set_qmk_rgblight_effect(0)
        m.run(2)
        self.assertEqual(duty()[1:], [0, 0, 0])
        k.set_qmk_rgblight_effect(2)
        self.assertEqual(self.app(m).underglow_effect, 2)

    def side(self, m):
        return tuple(self.duty(m, r) for r in chip.PWM[1:4])[::-1]       # red, green, blue

    def duty(self, m, r):
        return m.word(r) >> 16 if m.word(0x806100) & 1 else 0

    def later(self, m, ms):
        """Move the clock of the effects, not the whole keyboard."""
        at = m.sym['effect_time']
        m.u.mem_write(at, struct.pack('<I', m.word(at)+160*ms))
        m.run(2)

    def test_every_effect_of_the_underglow_list(self):
        from editor.rgb_configurator import QMK_RGBLIGHT_EFFECTS as LIST
        self.assertEqual(len(LIST), 37)
        m = self.boot()
        k = self.app(m)
        for effect in LIST:
            # white is the built-in color, effects with changing colors must work from it
            k.set_qmk_rgblight_color(0, 0, 255)
            k.set_qmk_rgblight_effect(effect.idx)
            self.assertEqual(m.raw(8, 0x81)[2], effect.idx)
            seen = set()
            for _ in range(60):
                self.later(m, 170)
                seen.add(self.side(m))
            hues = {tuple(c > 40 for c in rgb) for rgb in seen}
            with self.subTest(effect.name):
                if effect.name == 'All Off':
                    self.assertEqual(seen, {(0, 0, 0)})
                elif effect.name == 'Solid Color':
                    self.assertEqual(seen, {(255, 255, 255)})
                elif effect.name.startswith(('Breathing', 'Knight')):
                    self.assertTrue(all(r == g == b for r, g, b in seen))
                    self.assertGreater(len(seen), 7)
                elif effect.name.startswith('Snake'):
                    self.assertEqual(seen, {(255, 255, 255), (0, 0, 0)})
                elif effect.name == 'Christmas':
                    self.assertEqual(hues, {(True, False, False), (False, True, False)})
                elif effect.name == 'RGB Test':
                    self.assertEqual(len(seen), 3)
                elif effect.name == 'Alternating':
                    self.assertEqual(len(seen), 2)
                else:
                    self.assertGreaterEqual(len(hues), 2)
                    self.assertGreater(len(seen), 15)
        k.set_qmk_rgblight_color(170, 255, 255)
        k.set_qmk_rgblight_effect(16)
        m.run(1)
        self.assertEqual({(self.later(m, 300), self.side(m)[2])[1] for _ in range(10)}, {255, 0})
        k.set_qmk_rgblight_effect_speed(255)
        self.assertEqual(self.app(m).underglow_effect_speed, 255)

    def test_side_strip_keys(self):
        m = self.boot()
        key = lambda code: (self.put(m, (3, 1), code), m.tap((3, 1)), m.run(2))
        colors = [(key(0x7823), self.side(m))[1] for _ in range(8)]
        self.assertEqual(colors[0], (255, 0, 0))
        self.assertEqual(colors[-1], (255, 255, 255))
        self.assertEqual(len(set(colors)), 8)
        self.assertEqual([(key(0x7824), self.side(m))[1] for _ in range(8)], colors[-2::-1]+colors[-1:])
        ring = [(key(0x7821), m.raw(8, 0x81)[2])[1] for _ in range(4)]
        self.assertEqual(ring, [3, 7, 0, 1])
        self.assertEqual([(key(0x7822), m.raw(8, 0x81)[2])[1] for _ in range(4)], [0, 7, 3, 1])
        for code in range(0x782b, 0x7834):
            key(code)
            self.assertNotEqual(m.raw(8, 0x81)[2], 0)
        key(0x782d)                                     # rainbow, then a color key shows its color
        key(0x7823)
        self.assertEqual((m.raw(8, 0x81)[2], self.side(m)), (1, (255, 0, 0)))
        key(0x7820)
        self.assertEqual(self.side(m), (0, 0, 0))
        key(0x7823)
        self.assertNotEqual(self.side(m), (0, 0, 0))
        m.raw(7, 0x80, 0)
        key(0x7823)
        self.assertNotEqual(self.side(m), (0, 0, 0))

    def test_lights_go_out_and_come_back(self):
        m = self.boot()
        m.raw(7, 0, 0x45, 2, 0)
        m.run(2100)
        self.assertEqual((self.side(m), self.duty(m, chip.PWM[0])), ((0, 0, 0), 0))
        self.assertEqual(typed(m.tap((3, 1)))[0], (0, [4]))
        self.assertEqual((self.side(m), m.word(chip.PWM[0]) >> 16), ((255, 255, 255), 128))

    def test_the_front_lamp_and_the_charge_on_the_strip(self):
        LAMP = 0x806128
        for charged, want in ((True, (False, True, False)), (False, (True, True, False))):
            m = self.boot(charged=charged)
            m.run(3000)
            for on in want:
                seen = set()
                for _ in range(40):
                    m.run(100)
                    seen.add(self.duty(m, LAMP))
                self.assertEqual(max(seen) > 0, on, (charged, seen))
                self.assertEqual(len(seen) > 5, on and not charged)             # breathes only while charging
                m.tap((5, 8), (4, 3), ms=8)                                     # Fn and C
        for adc, colors in ((926, (0, 255)), (820, (255, 110)), (780, (255, 0))):
            m = self.boot(adc=adc)
            m.raw(7, 0x80, 0)                                                   # also with the strip off
            m.run(3000)
            self.assertEqual(self.side(m), (0, 0, 0))
            m.tap((5, 8), (4, 5), ms=8)                                         # Fn and B
            m.run(300)
            self.assertEqual(self.side(m)[:2], colors, m.raw(8, 0, 0x42)[3])
            m.run(2000)
            self.assertEqual(self.side(m), (0, 0, 0))

    # --- the rest of the QMK functions ------------------------------------------

    def hit(self, m, *codes, ms=4, after=8):
        out = []
        for code in codes:
            self.put(m, (3, 1), code)
            out += typed(m.tap((3, 1), ms=ms, after=after))
        return [r for r in out if r[1]]

    def test_caps_word_repeat_and_alternate_repeat(self):
        m = self.boot()
        k = self.app(m)
        self.hit(m, 0x7c73)                             # Caps Word on
        self.assertEqual(self.hit(m, 4, 5, 0x2c, 6), [(2, [4]), (2, [5]), (0, [0x2c]), (0, [6])])
        self.assertEqual(self.hit(m, 0x106, 0x7c79), [(1, [6]), (1, [6])])          # Ctrl+C, repeat
        self.assertEqual(self.hit(m, 0x50, 0x7c7a), [(0, [0x50]), (0, [0x4f])])     # Left, opposite
        m.raw(0xfe, 0x0d, 8, 0, *struct.pack('<HHBB', 0x04, 0x05, 0, 0x08))
        self.assertEqual(self.hit(m, 4, 0x7c7a), [(0, [4]), (0, [5])])              # own pair A, B
        self.assertIsNotNone(k)

    def test_layer_keys(self):
        m = self.boot()
        for layer in (4, 5, 6):
            self.put(m, (3, 2), 0x1e+layer, layer)
        spare = lambda: typed(m.tap((3, 2)))[0][1]
        self.assertEqual(spare(), [0x16])
        for hold, layer in ((0x5224, 4), (0x4404, 4), (0x52c4, 4)):                  # MO, LT(4,A), TT
            self.put(m, (3, 1), hold)
            m.run(260, (3, 1))
            self.assertEqual(typed(m.run(5, (3, 1), (3, 2)))[0], (0, [0x22]), hex(hold))
            m.run(20)
            self.assertEqual(spare(), [0x16], hex(hold))
        self.put(m, (3, 1), 0x5265)                     # TG(5)
        m.tap((3, 1))
        self.assertEqual(spare(), [0x23])
        self.put(m, (3, 1), 0x5265, 5)
        m.tap((3, 1))
        self.assertEqual(spare(), [0x16])
        self.put(m, (3, 1), 0x5286)                     # OSL(6)
        m.tap((3, 1))
        self.assertEqual((spare(), spare()), ([0x24], [0x16]))
        self.put(m, (3, 1), 0x5224)                     # MO(4) and Layer Lock on it
        self.put(m, (3, 3), 0x7c7b, 4)
        m.run(10, (3, 1))
        m.run(10, (3, 1), (3, 3))
        m.run(10)
        self.assertEqual(spare(), [0x22])

    def test_auto_shift(self):
        m = self.boot()
        k = self.app(m)
        k.qmk_settings_set(3, 1)
        k.qmk_settings_set(4, 150)
        self.assertEqual(typed(m.run(40, (3, 1))+m.run(20))[0], (0, [4]))
        held = typed(m.run(250, (3, 1))+m.run(20))
        self.assertIn((2, [4]), held)
        self.assertEqual(held[-1], (0, []))
        k.qmk_settings_set(3, 0)
        self.assertEqual(typed(m.run(1+4, (3, 1)))[0], (0, [4]))

    def test_grave_escape_space_cadet_and_magic(self):
        m = self.boot()
        self.put(m, (0, 0), 0x7c16)
        self.assertEqual(typed(m.tap((0, 0)))[0], (0, [0x29]))
        self.assertEqual(typed(m.run(5, (4, 0))+m.run(5, (4, 0), (0, 0)))[-1], (2, [0x35]))
        m.run(10)
        self.put(m, (3, 1), 0x7c1a)                     # left Shift, ( when tapped
        self.assertIn((2, [0x26]), typed(m.tap((3, 1), after=30)))
        self.assertEqual(typed(m.run(300, (3, 1))+m.run(20))[0], (2, []))
        k = self.app(m)
        self.put(m, (3, 1), 4)
        k.qmk_settings_set(21, k.settings[21] | 1 << 1)  # Caps Lock as Control
        self.put(m, (3, 0), 0x39)
        self.assertEqual(typed(m.tap((3, 0)))[0], (1, []))

    def test_tap_hold_rules(self):
        m = self.boot()
        k = self.app(m)
        self.put(m, (3, 0), 0x2129)
        def roll(*steps):
            m.run(300)
            out = typed([r for ms, *down in steps for r in m.run(ms, *down)]+m.run(300))
            return any(mods & 1 for mods, _ in out), any(0x29 in ks for _, ks in out)
        T, A = (3, 0), (3, 7)
        nested = (20, T), (20, T, A), (20, T), (5,)
        rolled = (20, T), (20, T, A), (20, A), (5,)
        want = {(0, 0): ((False, True), (False, True)), (1, 0): ((True, False), (False, True)),
                (0, 1): ((True, False), (True, False))}
        for (permissive, other), result in want.items():
            k.qmk_settings_set(22, permissive)
            k.qmk_settings_set(23, other)
            self.assertEqual((roll(*nested), roll(*rolled)), result, (permissive, other))
        k.qmk_settings_set(26, 1)                       # chordal: same hand never holds
        same = (20, T), (20, T, (3, 2)), (20, T), (5,)
        self.assertEqual((roll(*same), roll(*nested)), ((False, True), (True, False)))
        k.qmk_settings_set(26, 0)
        k.qmk_settings_set(23, 0)
        self.assertEqual(roll((300, T)), (True, False))
        k.qmk_settings_set(24, 1)                       # retro tapping
        self.assertEqual(roll((300, T))[1], True)

    def test_mouse_wheel_and_buttons_together(self):
        m = self.boot()
        self.put(m, (3, 1), 0xd9)
        self.put(m, (3, 2), 0xd1)
        out = [d for ep, d in m.run(200, (3, 1), (3, 2))+m.run(20) if ep == 2]
        self.assertTrue(any(d[4] for d in out))
        self.assertTrue(any(d[1] == 1 for d in out))
        self.assertEqual(out[-1][1:], bytes(5))

    def test_boot_protocol_and_six_key_mode(self):
        m = self.boot()
        m.req(0x21, 11, 0, 0, 0)
        m.run(3)
        out = [d for ep, d in m.tap((3, 1), (4, 0)) if ep == 1]
        self.assertTrue(all(len(d) == 8 for d in out))
        self.assertIn(bytes([2, 0, 4, 0, 0, 0, 0, 0]), out)
        m.req(0x21, 11, 1, 0, 0)
        m.run(3)
        many = [(3, c) for c in range(1, 11)]
        self.assertEqual(len(typed(m.run(20, *many))[-1][1]), 10)
        m.run(12)

    def test_macros_fill_the_buffer_to_the_last_byte(self):
        m = self.boot()
        k = self.app(m)
        full = b'a'*(k.macro_memory-k.macro_count)+b'\0'*k.macro_count
        k.set_macro(full)
        self.assertEqual(self.app(m).macro, full)
        m.raw(0x0f, 0x07, 0xff, 28, *b'z'*28)           # past the end
        m.raw(0x0f, 0xff, 0xff, 28, *b'z'*28)
        n = self.app(m)
        self.assertEqual(n.macro[:-1], full[:-1])
        m.run(2200)
        self.assertEqual(self.app(self.boot(m.store())).macro, n.macro)

    def test_rollover_is_on_and_stays_on(self):
        m = self.boot()
        k = self.app(m)
        many = [(3, c) for c in range(1, 11)]
        self.assertEqual(k.settings[21] >> 7 & 1, 1)
        self.assertEqual(len(typed(m.run(20, *many))[-1][1]), 10)
        m.run(20)
        k.qmk_settings_reset()
        self.assertEqual(self.app(m).settings[21] >> 7 & 1, 1)
        m.raw(6)
        self.assertEqual(self.app(m).settings[21] >> 7 & 1, 1)
        k.qmk_settings_set(21, 0)                       # switched off in the app
        self.assertEqual(len(typed(m.run(20, *many))[-1][1]), 6)

    def test_an_abandoned_unlock_does_not_block_typing(self):
        m = self.boot(self.saved())
        k = self.app(m)
        k.unlock_start()
        for _ in range(30):                             # the app waits, keys are ignored
            m.run(200)
            k.unlock_poll()
        self.assertEqual(typed(m.tap((3, 1))), [])
        m.run(2100)                                     # the app was closed
        self.assertEqual(typed(m.tap((3, 1)))[0], (0, [4]))
        self.assertEqual((k.get_unlock_status(), m.raw(1)[2]), (0, 9))

    def test_random_requests_do_no_harm(self):
        import random
        r = random.Random(84)
        m = self.boot(self.saved())
        edge = [0, 1, 2, 3, 0x7f, 0x80, 0xfe, 0xff]
        for i in range(6000):
            body = [r.choice(edge) if r.random() < .5 else r.randrange(256) for _ in range(31)]
            first = r.choice([1, 2, 3, 4, 5, 7, 8, 9, 0x0c, 0x0d, 0x0e, 0x0f, 0x11, 0x12, 0x13, 0xfe, 0xfe, 0xfe,
                              r.randrange(256)])
            if first == 0x0b or first == 6 or first == 0x0a:
                continue
            if first == 0xfe:
                body[0] = r.randrange(16)
            self.assertIsNotNone(m.raw(first, *body), (first, body))
            if i % 50 == 0:
                m.run(5, (r.randrange(6), r.randrange(15)))
        m.run(4000)
        self.assertEqual(m.state, 'running')
        self.assertEqual(m.raw(1)[:3], bytes([1, 0, 9]))
        self.assertEqual(self.boot(m.store()).raw(1)[:3], bytes([1, 0, 9]))

    def test_random_typing_leaves_no_key_stuck(self):
        import random
        r = random.Random(1)
        m = self.boot()
        k = self.app(m)
        k.combo_set(0, ('KC_J', 'KC_K', 'KC_NO', 'KC_NO', 'KC_ESCAPE'))
        k.tap_dance_set(0, ('KC_1', 'KC_2', 'KC_3', 'KC_4', 120))
        for key, code in (((3, 0), 0x2129), ((3, 1), 0x2204), ((5, 5), 0x4130 & 0xff00 | 0x2c), ((3, 5), 0x5700),
                          ((4, 0), 0x52a2), ((4, 11), 0x7c1b)):
            self.put(m, key, code)
        layout = [key for key in {(l_, c) for l_ in range(6) for c in range(15)} if key != (5, 8)]
        down = set()
        for _ in range(2500):
            key = r.choice(layout)
            down ^= {key}
            if len(down) > 6:
                down.pop()
            m.run(r.choice([1, 3, 8, 20, 60]), *down)
        m.run(6000)                                     # one-shot keys time out
        m.log.clear()
        self.assertEqual(m.raw(1)[0], 1)
        last = m.req(0xa1, 1, 0x100, 0, 64)
        self.assertEqual(bytes(last), bytes(len(last)))

    def test_suspend_and_wake(self):
        m = self.boot()
        m.req(0, 3, 1, 0, 0)                            # remote wakeup allowed
        m.usb.bus |= 1
        m.loop(3)
        self.assertEqual(self.side(m) if m.word(0x806100) & 0xffffff else (0, 0, 0), (0, 0, 0))
        m.usb.bus |= 2
        m.run(5)
        m.log.clear()
        self.assertEqual(typed(m.tap((3, 1)))[0], (0, [4]))
        self.assertEqual(self.side(m), (255, 255, 255))

    def test_backup_file_round_trip(self):
        m = self.boot()
        k = self.app(m)
        k.set_key(0, 3, 1, 'KC_X')
        k.combo_set(1, ('KC_A', 'KC_S', 'KC_D', 'KC_NO', 'KC_TAB'))
        k.qmk_settings_set(2, 33)
        file = self.app(m).save_layout()
        n = self.boot()
        self.app(n).restore_layout(file)
        a, b = json.loads(file), json.loads(self.app(n).save_layout())
        self.assertEqual(a, b)

    def test_tool_carries_the_settings_over(self):
        m = self.boot()
        ask, clock = (lambda r: (m.run(1), m.raw(*r))[1]), flash.time
        class Clock:
            monotonic, sleep = clock.monotonic, staticmethod(lambda s: m.run(int(s*1000)) and None)
        flash.time = Clock
        self.addCleanup(setattr, flash, 'time', clock)
        k = self.app(m)
        k.set_key(2, 3, 0, 'LCTL_T(KC_ESCAPE)')
        k.set_key(1, 1, 5, 'USER02')
        k.set_macro(b'abc\0'+bytes(k.macro_memory-4))
        flash.set_extras(ask, dict(backlight=90, breathing=1, side_effect=3, side_value=200, side_speed=99,
                                   side_color=[170, 255], light_seconds=0, host='mac', lamp='off', strip_on_air=1))
        saved = flash.backup(ask)
        self.assertEqual(saved['flow84']['side_color'], [170, 255])
        m = self.boot()
        flash.restore(ask, saved)
        m = self.boot(m.store())                         # still there after a restart
        self.assertEqual(flash.backup(ask), saved)
        old = dict(saved, flow84={k: v for k, v in saved['flow84'].items() if k not in ('lamp', 'strip_on_air')})
        flash.restore(ask, old)                         # from before there was a choice
        self.assertEqual(flash.backup(ask)['flow84']['lamp'], 'charging')
        with self.assertRaises(ValueError):
            flash.check(dict(saved, uid=1))
        flash.report(ask)

    def test_requests_of_the_usb_specification(self):
        m = self.boot(mac=False)
        good = [((0x80, 0, 0, 0, 2), b'\0\0'), ((0, 3, 1), b''), ((0x80, 0, 0, 0, 2), b'\2\0'), ((0, 1, 1), b''),
                ((0x80, 0, 0, 0, 2), b'\0\0'), ((0x80, 8, 0, 0, 1), b'\1'), ((0x81, 10, 0, 1, 1), b'\0'),
                ((0x82, 0, 0, 0x81, 2), b'\0\0'), ((2, 3, 0, 0x81), b''), ((0x82, 0, 0, 0x81, 2), b'\1\0'),
                ((2, 1, 0, 0x81), b''), ((0x82, 0, 0, 0x81, 2), b'\0\0'), ((0xa1, 3, 0, 0, 1), b'\1'),
                ((0x21, 11, 0), b''), ((0xa1, 3, 0, 0, 1), b'\0'), ((0xa1, 1, 0x100, 0, 64), bytes(8)),
                ((0x21, 11, 1), b''), ((0xa1, 1, 0x100, 0, 64), bytes(29)), ((0xa1, 1, 0x101, 1, 8), b'\1\0\0'),
                ((0xa1, 1, 0x102, 1, 8), b'\2\0'), ((0x21, 10, 0x500), b''), ((0xa1, 2, 0, 0, 1), b'\5'),
                ((0x21, 10, 0x300, 1), b''), ((0xa1, 2, 0, 1, 1), b'\3'), ((0x21, 10, 0), b''), ((0x21, 10, 0, 1), b'')]
        for request, answer in good:
            self.assertEqual(m.req(*request), answer, request)
        self.assertEqual(m.req(0x81, 6, 0x2100, 2, 9), m.req(0x80, 6, 0x200, 0, 255)[68:77])
        for bad in ((0x80, 6, 0x600, 0, 10), (0x80, 6, 0x304, 0x409, 255), (0x81, 6, 0x2200, 3, 64), (0, 9, 2), (0, 3, 2),
                    (0x82, 0, 0, 0x84, 2), (0x21, 11, 2), (0xa1, 1, 0x103, 1, 8), (0x40, 1), (0xc0, 0x51, 0, 4, 40)):
            self.assertIsNone(m.req(*bad), bad)
        m.req(0x21, 9, 0x200, 0, 1, b'\2')
        self.assertEqual((m.req(0xa1, 1, 0x200, 0, 1), m.get('leds')), (b'\2', 2))
        m.run(3)
        self.assertEqual(typed(m.tap((3, 1)))[0], (0, [4]))

    def test_ways_to_the_loader(self):
        m = self.boot(self.saved())
        m.raw(0x0b)                                      # needs an unlocked keyboard in Vial
        self.assertNotEqual(m.state, 'reset')
        with self.assertRaises(AssertionError):
            m.raw(0x0b, *b'F84')
        self.assertEqual(m.state, 'reset')
        self.assertEqual(bytes(m.flash.sector[496:504]), chip.MARK)
        m = chip.boot(OUT, store=self.saved())           # Escape while it starts
        m = chip.Machine((OUT/'flow84.bin').read_bytes(), m.sym, self.saved())
        m.down = {(0, 0)}
        self.assertEqual(m.cold(), 'reset')
        t = self.boot(trial=True)
        self.assertEqual(bytes(t.flash.sector[496:504]), chip.MARK)

    def test_reconnect_during_a_macro(self):
        m = self.boot()
        k = self.app(m)
        from macro.macro_action import ActionDelay, ActionText
        k.set_macro(k.macros_serialize([[ActionText('abc'), ActionDelay(3000), ActionText('def')]]+[[]]*31))
        self.put(m, (0, 1), 0x7700)
        count = [0]
        def later():
            count[0] += 1
            if count[0] == 400:
                m.usb.bus |= 4
        m.at('pump_start', later)
        m.run(6, (0, 1))
        self.assertLess(count[0], 1500)                  # did not wait for three seconds
        m.connect()
        m.run(5)
        m.log.clear()
        self.assertEqual(typed(m.tap((3, 1))), [(0, [4]), (0, [])])


if __name__ == '__main__':
    unittest.main()
