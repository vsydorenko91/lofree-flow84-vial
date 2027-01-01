"""Without a computer on the cable: radio, link, pairing, slots, sleep."""
import asyncio
import random
import struct
import unittest

from bumble.pairing import PairingConfig, PairingDelegate

import chip
from computer import Central, play

OUT = chip.ROOT/'out'


def text(keys):
    return [k[2] for k in keys if k[2]]


def steps(m, n):
    for _ in range(n):
        m.loop()
        if m.state != 'running':
            return


def seconds(m, n):
    for _ in range(n):
        if m.state == 'running':
            m.radio.time += 16*3200
            steps(m, 1)


def counters(m):
    """Events, missed, skipped, left out."""
    return struct.unpack('<4I', m.u.mem_read(m.sym['link_count'], 16))


class Bluetooth(unittest.TestCase):
    kept = None                                 # the settings after a pairing

    def boot(self, store=None, slow_curve=False, **k):
        k = dict(cable=False, lever='bt', peer=Central()) | k
        m = chip.boot(OUT, store=store, **k)
        if slow_curve:                          # 1.4 s for a multiplication, as measured
            m.at('ecc_yield', lambda: setattr(m.radio, 'time', m.radio.time+16))
        return m

    def paired(self):
        if not Bluetooth.kept:
            m = self.boot()

            async def story(desk):
                await desk.pair(await desk.computer())
                await desk.ticks(200)
            play(m, story)
            Bluetooth.kept = m.store()
        return Bluetooth.kept

    # --- a computer ----------------------------------------------------------------

    def test_pairing_typing_and_a_second_slot(self):
        m = self.boot()

        async def story(desk):
            dev = await desk.computer()
            a = await desk.pair(dev)
            del a.keys[:]
            for key in ((3, 1), (3, 2), (3, 3)):
                await desk.tap(key)
            self.assertEqual((text(a.keys), a.keys[-1]), ([4, 22, 7], bytes(8)))
            self.assertEqual(m.word(chip.PWM[0]) >> 16 & 255, 128)              # the usual light is back
            del a.keys[:]
            for i in range(1, 10):
                await desk.tap((3, i), ms=25, after=25)
            await desk.ticks(300)
            self.assertEqual(text(a.keys), [4, 22, 7, 9, 10, 11, 13, 14, 15])
            await desk.slot(2)
            b = await desk.find(dev)
            self.assertNotEqual(str(b), str(a.address))
            self.assertFalse(desk.get('ready'))
            await desk.slot(1)
            b = await desk.again(dev, a)                                        # without the code
            await desk.tap((3, 4))
            self.assertEqual(text(b.keys), [9])
            n, asleep = counters(m)[3], m.radio.halts
            await desk.ticks(3000)                                              # nobody has anything to say
            self.assertGreater(counters(m)[3]-n, 100)
            self.assertGreater(m.radio.halts-asleep, 20)
            del b.keys[:]
            await desk.tap((3, 5))
            self.assertEqual(text(b.keys), [10])
            await desk.ticks(1500)
            await b.peer.write_value(b.reports[1].handle, b'\x02', with_response=True)
            await desk.ticks(200)
            self.assertEqual(desk.get('leds'), 2)
        play(m, story)
        Bluetooth.kept = m.store()

    def test_the_strip_waits_for_its_key(self):
        m = self.boot()
        strip = lambda: any(m.word(r) >> 16 & 255 for r in chip.PWM[1:])

        async def story(desk):
            await desk.pair(await desk.computer())
            seen = []
            for _ in range(5):                  # Fn and the left arrow
                m.down = {(5, 8)}
                await desk.ticks(40)
                m.down = {(5, 8), (4, 13)}
                await desk.ticks(40)
                m.down = set()
                await desk.ticks(40)
                seen.append(max([strip()]+[await desk.ticks(200) or strip() for _ in range(8)]))
            self.assertEqual(seen, [True, True, True, False, True])
        play(m, story)

    def test_deep_sleep_between_events(self):
        m = self.boot()

        async def story(desk):
            a = await desk.pair(await desk.computer())
            del m.radio.dozes[:]
            await desk.ticks(500)
            self.assertFalse(m.radio.dozes)                                     # the lights are on
            m.u.mem_write(m.sym['unused'], (595000).to_bytes(4, 'little'))      # almost ten minutes later
            await desk.ticks(8000)
            self.assertEqual(m.word(chip.PWM[0]-8) & 0xffffff, 0)
            del m.radio.dozes[:]
            before, from_, wrong = counters(m), desk.ms, m.peer.wrong
            await desk.ticks(60000)
            events, missed, skipped, rested = (b-a for a, b in zip(before, counters(m)))
            self.assertEqual((missed, skipped, m.peer.wrong), (0, 0, wrong))
            self.assertGreater(sum(m.radio.dozes)/3.2/(desk.ms-from_), .6)      # a pass takes a millisecond here
            self.assertGreater(rested, 25*events)
            self.assertLess(max(map(abs, m.radio.offs[-40:])), 50)
            for at in (3, 500, 1000):                                           # no first key is lost
                await desk.ticks(2000)
                del a.keys[:]
                m.radio.touch = at, {(3, 2)}
                while m.radio.touch:
                    await desk.ticks(1)
                pressed = desk.ms
                while not a.keys:
                    await desk.ticks(1)
                self.assertLess(desk.ms-pressed, 45)
                m.down = set()
                await desk.ticks(200)
                self.assertEqual(text(a.keys), [22])
            self.assertEqual(desk.get('ready'), 1)
        play(m, story)

    def test_two_impatient_computers_with_private_addresses(self):
        """Both give up after 0.72 s and change the channels all the time. The curve takes 1.4 s."""
        m = self.boot(slow_curve=True, peer=Central(timeout=72, restless=40))

        async def story(desk):
            phone = await desk.computer('Phone', 'F1:F2:F3:F4:F5:F7')
            p = await desk.pair(phone)
            await desk.slot(2, 2300)
            mac = await desk.computer()
            c = await desk.pair(mac)
            for _ in range(3):
                for n, dev, known in ((1, phone, p), (2, mac, c)):
                    await desk.slot(n)
                    x = await desk.again(dev, known, private=True)
                    await desk.tap((3, 1))
                    await desk.tap((3, 2))
                    self.assertEqual(text(x.keys), [4, 22])
        play(m, story)

    def test_link_layer(self):
        """Answers, losses, new channels and timing, a pause over an instant, both ways to end."""
        m = self.boot()
        c = m.peer
        steps(m, 2600)
        def connect():
            c.reset()
            c.wanted = b'\x01\x02\x03\x04\x05\x46'
            steps(m, 700)
            self.assertTrue(m.get('link') and c.due)
        def missed():
            return counters(m)[1]
        connect()
        self.assertEqual(c.wrong, 0)
        c.queue += [(3, b'\x08'+bytes(8)), (3, b'\x0c\x09\x0f\0\0\0'), (3, b'\x14'+bytes(8)), (3, b'\x12'),
                    (2, b'\x03\0\4\0\x02\xb9\0')]
        steps(m, 800)
        self.assertEqual([b[0] for k, b in c.got if k == 3], [9, 12, 7, 0x13])
        self.assertIn(b'\3\0\4\0\3', [b[:5] for k, b in c.got if k == 2])
        del c.got[:]
        at = c.n
        c.lose |= {('rx', at+2), ('tx', at+3), ('tx', at+4), ('rx', at+6), ('tx', at+8)}
        c.queue += [(2, b'\x07\0\4\0\x10'+bytes([i, 0])+b'\xff\xff\0\x28') for i in range(1, 6)]
        steps(m, 900)
        self.assertEqual(len([b for k, b in c.got if k == 2]), 5)
        c.remap(bytes([0xff, 0xff, 0, 0, 0]), 8)
        steps(m, 600)
        c.update(12, 0, 300, 8)
        before = missed()
        steps(m, 900)
        self.assertEqual((c.interval, c.wrong), (12, 0))
        self.assertLessEqual(missed()-before, 1)
        at = c.n+6
        c.remap(c.MAP, 6)
        while c.n < at-1:
            steps(m, 1)
        m.radio.time += 16*3*4*c.interval       # nothing runs for three intervals
        steps(m, 600)
        self.assertEqual((m.get('link'), c.wrong), (1, 0))
        c.queue.append((3, b'\x02\x13'))        # the computer ends it
        steps(m, 100)
        self.assertFalse(m.get('link'))
        connect()
        c.moved = True
        c.dead = True                           # and now without a word
        steps(m, 2600)
        self.assertFalse(m.get('link'))

    def talk(self, m, *packets):
        """Raw packets from a computer that follows no rules. Returns the answers."""
        c = m.peer
        steps(m, 2600 if not m.get('started') else 1)
        if not m.get('link'):
            c.reset()
            c.wanted = b'\x01\x02\x03\x04\x05\x46'
            steps(m, 700)
            self.assertTrue(m.get('link'))
        out = []
        for channel, data in packets:
            del c.got[:]
            pdu = struct.pack('<HH', len(data), channel)+data
            for i in range(0, len(pdu), 27):
                c.queue.append((1 if i else 2, pdu[i:i+27]))
            steps(m, 400)
            got = b''.join(b for k, b in c.got if k != 3)
            out.append(got[4:] if got else None)
        return out

    def test_a_stranger_gets_nothing(self):
        for store, denied in ((None, 5), (self.paired(), 15)):
            m = self.boot(store)
            handle = {}
            for h in range(1, 60):
                answer, = self.talk(m, (4, struct.pack('<BHH', 4, h, h)))
                if answer[0] == 1:
                    break
                handle.setdefault(struct.unpack('<H', answer[4:6])[0], []).append(h)
            self.assertEqual(len(handle[0x2a4d]), 5)
            for h in handle[0x2a4d]+handle[0x2a19]:
                self.assertEqual(self.talk(m, (4, struct.pack('<BH', 10, h))), [bytes([1, 10, h, 0, denied])])
            for h in handle[0x2902]:
                self.assertEqual(self.talk(m, (4, struct.pack('<BHH', 0x12, h, 1))), [bytes([1, 0x12, h, 0, denied])])
            lights = handle[0x2a4d][1]
            self.assertEqual(self.talk(m, (4, struct.pack('<BHB', 0x12, lights, 2))), [bytes([1, 0x12, lights, 0, denied])])
            m.down = {(3, 1)}
            self.assertEqual(self.talk(m, (4, b'\x0a\x03\x00')), [b'\x0bFlow84 Vial'])        # and no key report
            m.down = set()
            for h, answer in ((0, b'\x01\x0a\0\0\x01'), (200, b'\x01\x0a\xc8\0\x01')):
                self.assertEqual(self.talk(m, (4, struct.pack('<BH', 10, h))), [answer])
            del m.peer.got[:]
            seconds(m, 61)                      # and does not keep the place
            steps(m, 400)
            self.assertFalse(m.get('link'))

    def test_pairing_is_refused_without_a_code(self):
        m = self.boot()
        ask = lambda *a: self.talk(m, (6, bytes([1, *a])))[0]
        self.assertEqual(ask(3, 0, 13, 16, 2, 2), b'\x05\x03')           # cannot show a code
        self.assertEqual(ask(1, 0, 5, 16, 2, 2), b'\x05\x03')            # the old way
        self.assertEqual(ask(1, 0, 13, 7, 2, 2), b'\x05\x06')            # a short key
        self.assertEqual(ask(1, 1, 13, 16, 2, 2), b'\x05\x02')
        self.assertEqual(ask(1, 0, 13, 16, 2, 2), b'\x02\x02\0\x0d\x10\x02\x02')
        self.assertEqual(self.talk(m, (6, b'\x0d'+bytes(16)))[0], b'\x05\x08')     # out of order
        self.assertEqual(ask(1, 0, 13, 16, 2, 2)[0], 2)
        self.assertEqual(self.talk(m, (6, b'\x0c'+b'\x01'*64))[0], b'\x05\x0b')   # not a point of the curve
        self.assertEqual(self.record(m)['paired'], 0)

    def test_a_wrong_code_and_escape(self):
        for keys in ([(1, 1)]*6+[(5, 12)], [(1, 1), (0, 0)], []):
            m = self.boot()

            async def story(desk):
                dev = await desk.computer()
                address = await desk.find(dev)
                c = await dev.connect(address, timeout=20)

                class Screen(PairingDelegate):
                    async def display_number(self, number, digits=6):
                        while desk.get('p') != 2:
                            await desk.ticks(5)
                        await desk.ticks(30)
                        for key in keys:
                            await desk.tap(key, ms=20, after=20)
                dev.pairing_config_factory = lambda _: PairingConfig(sc=True, mitm=True, bonding=True,
                                                                     delegate=Screen(PairingDelegate.DISPLAY_OUTPUT_ONLY))
                task = asyncio.create_task(c.pair())
                start = desk.ms
                while not task.done() and desk.get('link'):
                    await desk.ticks(100)
                self.assertLess(desk.ms-start, 32000 if not keys else 8000)
                self.assertFalse(desk.get('secure'))
                task.cancel()
            play(m, story)
            self.assertEqual(self.record(m)['paired'], 0)

    def test_random_packets_do_no_harm(self):
        r = random.Random(84)
        m = self.boot()
        ops = [2, 4, 6, 8, 10, 12, 16, 18, 0x52, 0x1e]
        for i in range(400):
            body = bytes(r.randrange(r.choice((2, 45, 256))) for _ in range(r.randrange(60)))
            channel = r.choice((4, 4, 4, 5, 6, 7))
            first = bytes([r.choice(ops) if r.random() < .8 else r.randrange(256)]) if channel == 4 else b''
            if not m.get('link'):
                self.talk(m)
            data = first+body
            pdu = struct.pack('<HH', len(data) if r.random() < .95 else r.randrange(300), channel)+data
            for k in range(0, len(pdu), 27):
                m.peer.queue.append((1 if k else 2, pdu[k:k+27]))
            steps(m, 60)
            self.assertEqual(m.state, 'running')
        steps(m, 6000)
        if not m.get('link'):
            self.talk(m)
        self.assertEqual(self.talk(m, (4, b'\x0a\x03\x00')), [b'\x0bFlow84 Vial'])

    # --- alone ------------------------------------------------------------------------

    def test_sleep_and_wake(self):
        m = self.boot(self.paired())
        steps(m, 2600)
        self.assertGreaterEqual(m.peer.adverts[-1][5], 0xc0)
        m.halts.clear()
        m.on_halt = lambda: len(m.halts) == 2 and setattr(m, 'down', {(0, 0)})
        seconds(m, 181)
        self.assertEqual((m.state, len(m.halts)), ('reset', 2))
        self.assertFalse(m.halts[0][0x806524] & 63)
        self.assertEqual(m.halts[0][0x806548] & 0xfec0ff, 0xfec0ff)
        self.assertEqual(m.word(0x800018), 1)   # the radio has no power
        m = chip.Machine((OUT/'flow84.bin').read_bytes(), m.sym, m.store(), cable=False, lever='bt', peer=Central())
        m.down = {(0, 0)}                       # the key that woke it does not open the loader
        self.assertEqual(m.cold(), 'running')

    def test_the_lever(self):
        store = self.paired()
        m = self.boot(store, cable=True)        # BT wins over a computer on the cable
        steps(m, 2600)
        self.assertTrue(m.get('air') and m.peer.adverts)
        m.lever = 'on'
        steps(m, 300)
        self.assertEqual(m.state, 'reset')
        for name in ('off',):                   # asleep: keys do nothing, the lever wakes
            for before in (None, 'bt'):
                m = self.boot(store, lever=before or name)
                steps(m, 2600 if before else 1)
                m.lever = name
                m.halts.clear()
                def halt():
                    if len(m.halts) < 3:
                        m.down = {(3, 1)}
                    else:
                        m.lever = 'bt' if name == 'on' else 'on'
                m.on_halt = halt
                steps(m, 4000)
                self.assertEqual((m.state, len(m.halts)), ('reset', 3), (name, before))

    def test_on_is_the_cable_alone(self):
        store = self.paired()
        for suspended in (False, True):
            m = self.boot(store, cable=True, lever='on')
            m.connect()
            self.assertTrue(m.tap((3, 1)))
            m.cable = False                     # pulled out while typing, or from a sleeping computer
            m.usb.bus |= suspended
            red = []
            m.on_halt = lambda: red.append(len(m.halts)) or (len(m.halts) >= 3 and setattr(m, 'down', {(3, 1)}))
            steps(m, 6000)
            self.assertFalse(m.peer.adverts, suspended)
            self.assertEqual(m.state, 'reset')  # a key wakes it
            m = self.boot(store, lever='on')    # to say no and to sleep again
            m.on_halt = lambda: len(m.halts) >= 3 and setattr(m, 'lever', 'bt')
            steps(m, 6000)
            self.assertFalse(m.peer.adverts)
            self.assertEqual(m.state, 'reset')  # and BT is BT

    def test_the_lever_ends_a_connection_properly(self):
        for cable in (True, False):
            m = self.boot()

            async def story(desk):
                await desk.pair(await desk.computer())
                m.cable = cable
                await desk.ticks(500)
                heard, incoming = [], m.peer.incoming
                m.peer.incoming = lambda kind, body: (incoming(kind, body), heard.append(m.peer.got[-1]))
                m.heard = heard
                m.on_halt = m.reset
                m.lever = 'on' if cable else 'off'
                while m.state != 'reset':
                    await desk.ticks(1)
            try:
                play(m, story)
            except AssertionError as e:
                self.assertEqual(str(e), 'reset')
            self.assertEqual(m.heard[-1], (3, b'\x02\x15'))        # goodbye
            r = self.record(m)
            self.assertEqual((r['why'], r['running']), (2 if cable else 1, 0))
            self.assertEqual(m.word(0x800018), 1)                   # the radio has no power

    def test_bluetooth_starts_after_the_usb_of_the_computer_fell_asleep(self):
        for unplug in (True, False):
            for lever_first in (True, False):
                m = self.boot(self.paired(), cable=True, lever='on')
                m.connect()
                m.run(20)
                m.usb.bus |= 1                          # suspended, as when the cable is pulled out
                asleep = []

                def halt():
                    pins, falling = m.halts[-1][0x806548], m.halts[-1][0x806540]
                    asleep.append(1)
                    high = 0x8000*m.cable | 0x4000*(m.lever in ('bt', 'off'))
                    self.assertEqual((pins & 0xc000, falling & 0xc000), (0xc000, high), 'cable or lever would not wake it')
                    if len(asleep) == 1:
                        m.cable = not unplug if not lever_first else m.cable
                        m.lever = 'bt' if lever_first else m.lever
                    elif len(asleep) == 2:
                        m.cable, m.lever = not unplug, 'bt'
                    elif len(asleep) > 15:
                        raise AssertionError('does not notice')
                m.on_halt = halt
                for _ in range(20):
                    steps(m, 400)
                    if m.state == 'reset':              # slept without a cable, and starts afresh
                        m = self.boot(m.store(), lever='bt', cable=m.cable)
                    if m.peer.adverts:
                        break
                self.assertTrue(asleep and m.peer.adverts, (unplug, lever_first))

    def test_lights_and_layers_without_a_computer(self):
        m = self.boot(self.wired(self.paired()))
        steps(m, 2600)
        self.assertEqual(m.get('default_layer_state', 4), 4)    # of the last computer on the cable
        seen = set()
        for _ in range(3000):
            m.loop()
            seen.add(tuple(m.word(r) >> 16 & 255 if m.word(0x806100) & 1 else 0 for r in chip.PWM[:3]))
        self.assertEqual(seen, {(160, 160, 0), (0, 0, 0)})

    def wired(self, store):
        m = self.boot(store, cable=True, lever='on')
        m.connect()
        self.assertTrue(m.tap((3, 1)))
        self.assertFalse(m.word(0x826200))      # nothing was sent by radio
        m.run(3000)
        return m.store()

    def test_a_low_battery_shows_red_and_saves_the_light(self):
        def light():
            return tuple(m.word(r) >> 16 & 255 if m.word(0x806100) & 1 else 0 for r in chip.PWM)
        for adc, on in ((900, True), (700, False)):
            m = self.boot()
            m.adc = adc

            async def story(desk):
                await desk.pair(await desk.computer())
                await desk.tap((3, 1))
                white, blue, green, red = light()
                self.assertEqual((white > 0, red > 0), (on, not on), light())   # the strip is dark without the USB
                await desk.ticks(2000)
                self.assertEqual(any(light()), on)
                m.u.mem_write(m.sym['unused'], (595000).to_bytes(4, 'little'))
                await desk.ticks(9000)
                self.assertFalse(any(light()))
            play(m, story)

    def test_battery_history_and_an_empty_battery(self):
        m = self.boot(self.paired())
        steps(m, 5000)
        seconds(m, 110)
        self.assertEqual(self.record(m)['voltage'][-1], m.get('mean', 2))
        m = self.boot(m.store())
        m.adc = 680                             # 3.09 V
        m.on_halt = lambda: setattr(m, 'down', {(3, 1)}) if len(m.halts) < 3 else setattr(m, 'cable', True)
        steps(m, 6000)
        self.assertEqual((m.state, len(m.halts)), ('reset', 3))                 # keys do not wake it
        before = self.record(m)
        self.assertEqual((before['why'], before['running']), (1, 0))
        m = self.boot(m.store())                # a planned end is not counted
        steps(m, 2600)
        self.assertEqual(self.record(m)['restarts'], before['restarts'])

    def record(self, m):
        """The newest copy of Memory in the flash."""
        best = None
        for at in range(0x4000, 0x8000, 512):
            c = m.store()[at:at+212]
            if c[:4] == b'1MLF' and (not best or c[4:8][::-1] > best[4:8][::-1]):
                best = c
        r = best[84:112]
        return dict(running=best[81], paired=best[80], why=r[0], slot=r[1], battery=r[2], restarts=r[3],
                    voltage=struct.unpack('<48H', best[112:208]), key=best[24:72])

    def test_pairings_survive_an_update_and_an_unplanned_restart_is_counted(self):
        m = self.boot(self.paired())            # nobody said goodbye after the pairing
        steps(m, 2600)
        m = self.boot(m.store(), cable=True, lever='on')                        # and here again
        m.connect()
        with self.assertRaises(AssertionError):
            m.raw(0x0b, *b'F84')
        self.assertEqual(m.state, 'reset')
        before = self.record(m)
        m = self.boot(settings=b'\xff'*512+m.flash.sector[512:])                # what the loader leaves
        steps(m, 2600)
        after = self.record(m)
        self.assertEqual((after['key'], after['paired'], after['restarts']), (before['key'], 1, 2))
        self.assertNotEqual(after['key'][:16], bytes(16))
        m = self.boot(m.store(), cable=True, lever='on', settings=b'\xff'*512+m.flash.sector[512:])
        m.connect()
        with self.assertRaises(AssertionError):
            m.raw(0x0b, *b'F84', 1)             # back to the stock
        self.assertEqual(m.flash.sector[512:], b'\xff'*512)

    def test_the_black_box_keeps_the_last_steps_before_a_hang(self):
        m = self.boot(self.paired())
        steps(m, 3000)
        for planned in (False, True):
            if planned:
                m.lever, m.cable = 'on', True
                steps(m, 300)
                self.assertEqual(m.state, 'reset')
            n = chip.Machine((OUT/'flow84.bin').read_bytes(), m.sym, m.store(), cable=True, lever='on')
            n.u.mem_write(0x407fc0, bytes(m.u.mem_read(0x407fc0, 64)))
            self.assertEqual(n.cold(), 'running')
            n.connect()
            count, ms, _, *places = struct.unpack('<3I16B', n.raw(8, 0, 0x4a)[3:31])
            if planned:
                self.assertEqual(count, 0)
            else:
                self.assertEqual(count, 1)
                self.assertGreater(ms, 2000)
                self.assertTrue(set(places) <= set(range(1, 20)) and len(set(places)) > 2, places)

    def test_trial_goes_on_air_and_ends_in_the_loader(self):
        m = chip.boot(OUT/'trial', peer=Central())
        m.connect()
        m.req(0x21, 9, 0x200, 2, 32, bytes([7, 0, 0x47, 1]).ljust(32, b'\0'))
        steps(m, 3000)
        self.assertTrue(m.get('air') and m.peer.adverts)
        seconds(m, 150)
        self.assertEqual((m.state, bytes(m.flash.sector[496:504])), ('reset', chip.MARK))


if __name__ == '__main__':
    unittest.main()
