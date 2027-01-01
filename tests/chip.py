"""The OE915 as far as this firmware uses it: processor, pins, USB, flash, battery input and radio.

Everything unexpected is an error: a register without its clock, a flash command without the
unlock words, a write outside the settings, columns read without the pin setup of the stock."""
from pathlib import Path
import random
import struct

from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_ARM, Uc
from unicorn.arm_const import UC_ARM_REG_PC, UC_CPU_ARM_926

ROOT = Path(__file__).resolve().parents[1]
LOADER = ROOT/'local/bootloader-d386f6ff.bin'
STORE, END = 0x20000, 0x28000
MARK = bytes.fromhex('123456789abcd11a')        # tells the loader to wait for an update
PWM = (0x806108, 0x806110, 0x806118, 0x806120)  # white, blue, green, red
# Registers as the loader leaves them, read from a keyboard.
ENTRY = {0x800000: 0x1b1, 0x800020: 0x29f, 0x800024: 0x1555, 0x800034: 0x40, 0x800038: 0x551, 0x80004c: 0x141500ff,
         0x806500: 0xffff, 0x806504: 0xff, 0x806508: 0xffff, 0x80650c: 0xff, 0x806510: 0xffff, 0x806514: 0xff,
         0x806518: 0xffff, 0x80651c: 0xff, 0x806520: 0xffff, 0x806524: 0xff}


class Flash:
    """Two settings sectors, the first with the update marker, and main flash behind the program."""
    BASE = 0x803000

    def __init__(self, m, store, settings):
        self.m, self.sector = m, bytearray(settings or b'\xff'*1024)
        m.u.mem_write(STORE, store or b'\xff'*(END-STORE))
        self.unlock, self.operations, self.cut, self.cut_image, self.protection = [], 0, None, None, 0xff
        m.hook(UC_HOOK_MEM_WRITE, self.write, self.BASE, self.BASE+0x27)
        m.hook(UC_HOOK_MEM_READ, lambda a, v: m.put(a, m.word(a) & ~1), self.BASE+4, self.BASE+4)

    def write(self, a, value):
        m, offset = self.m, a-self.BASE
        if offset == 0x24:
            self.protection &= value            # can only be raised until a reset
        if offset == 0:
            self.unlock = (self.unlock+[value])[-2:]
        if offset != 4 or not value & 1:
            return
        assert self.unlock == [0x58a9, 0xa958] and m.word(self.BASE+0x10) == 0xa5 and m.word(self.BASE+0x14) == 0xc3, \
            'flash command without unlock'
        at, kind = 4*m.word(self.BASE+8), value & 0x1c
        if value & 0x20:
            at -= 0x20000
            assert 0 <= at < 1024, 'outside of the settings'
            if kind == 0:
                m.u.mem_write(self.BASE+0xc, bytes(self.sector[at:at+4]))
            elif kind == 8:
                self.sector[at & ~511:(at & ~511)+512] = b'\xff'*512
            else:
                for i, byte in enumerate(m.u.mem_read(self.BASE+0xc, 4)):
                    self.sector[at+i] &= byte
            return
        assert self.protection >> at//0x8000 & 1, f'write to protected flash {at:#x}'
        assert STORE <= at < END-512 and kind in (4, 8), f'write outside the settings {at:#x}'
        if self.operations == self.cut:
            self.cut_image = m.store()
            m.u.emu_stop()
            return
        self.operations += 1
        if kind == 8:
            m.u.mem_write(at & ~511, b'\xff'*512)
        else:
            m.put(at, m.word(at) & m.word(self.BASE+0xc))


class Usb:
    """Control endpoint as the vendor code uses it, and three endpoints to the computer."""
    BASE = 0x804000

    def __init__(self, m):
        self.m, self.reg = m, bytearray(256)
        self.index = self.bus = self.tx = self.address = 0
        self.rx, self.csr, self.units = None, [0]*4, [0]*4
        self.fifo, self.sent = [bytearray() for _ in range(4)], [None]*4
        self.done = self.stall = self.flushed = False
        m.hook(UC_HOOK_MEM_READ, self.read, self.BASE, self.BASE+0xff)
        m.hook(UC_HOOK_MEM_WRITE, self.write, self.BASE, self.BASE+0xff)

    def clocked(self):
        assert not self.m.word(0x800020) & 0x81, 'USB register access with its clock gated hangs the chip'

    def read(self, a, value):
        self.clocked()
        off, ep = a-self.BASE, self.index
        if off == 6:
            v, self.bus = self.bus, 0
        elif off == 2:
            v, self.tx = self.tx, 0
        elif off in (3, 4, 5, 0x12):
            v = 0
        elif off == 0x0e:
            v = ep
        elif off == 0x11:
            v = self.csr[ep]
        elif off in (0x16, 0x17) and ep == 0:
            v = len(self.rx or b'') >> 8*(off-0x16) & 255
        elif off == 0x20 and ep == 0:
            v = self.rx.pop(0)
        else:
            assert off in (0, 1, 7, 0x80, 0x88, 0x94), f'USB read {off:#x} endpoint {ep}'
            v = self.reg[off]
        self.m.u.mem_write(a, bytes([v]))

    def write(self, a, value):
        self.clocked()
        off, ep = a-self.BASE, self.index
        if off == 0x0e:
            self.index = value
        elif off == 0:
            self.address = value
        elif off in (0x20, 0x24, 0x28, 0x2c):
            n = (off-0x20)//4
            self.fifo[n].append(value)
            assert len(self.fifo[n]) <= (64 if n == 0 else 8*self.units[n]), 'FIFO overflow'
        elif off == 0x10:
            self.units[ep] = value
        elif off == 0x12:
            self.flushed = value == 1
        elif off == 0x11 and ep == 0:
            if value == 0:
                assert not self.rx, 'packet released before it was read'
                self.rx = None
                self.csr[0] &= ~1
            elif value == 0x20:
                self.stall = True
            elif value in (2, 0x0a):
                self.sent[0], self.done = bytes(self.fifo[0]), value == 0x0a
                self.fifo[0].clear()
                self.csr[0] |= 2
            elif value == 0x80:
                self.csr[0] &= ~16
            else:
                assert value == 0x40 and self.flushed, f'control command {value:#x} is unknown to vendor code'
                self.flushed = False            # ready for the data stage
        elif off == 0x11:
            if value == 8:
                self.fifo[ep].clear()
                self.sent[ep], self.csr[ep] = None, 0
            elif value == 1:
                self.sent[ep], self.csr[ep] = bytes(self.fifo[ep]), 1
                self.fifo[ep].clear()
        else:
            assert off < 0x10 or off >= 0x80, f'USB write {off:#x}'
            self.reg[off] = value


class Pins:
    """Switch matrix, cable, charger and the lever."""
    COLUMNS = (12, 13, 14, 15, 0, 1, 2, 3, 11, 10, 9, 7, 6, 5, 4)

    def __init__(self, m):
        self.m = m
        m.hook(UC_HOOK_MEM_READ, self.read, 0x806500, 0x806524)

    def read(self, a, value):
        m = self.m
        if a in (0x806504, 0x806514):
            if m.word(0x806500) & 0xffff00 != 0xffff00 or m.word(0x806510) & 0xfefe00 != 0xfefe00:
                assert m.state not in ('running', 'stopped'), 'column inputs not enabled'
                return
            rows, pins = ~m.word(0x806524) & 63, 0xffff
            assert rows in (0, 63) or not rows & rows-1, 'one row at a time, or all of them'
            for row, column in m.down:
                if rows >> row & 1:
                    pins &= ~(1 << self.COLUMNS[column])
            self.byte(a, 0xff, pins >> (8 if a == 0x806514 else 0) & 255)
        elif a == 0x80650c:
            self.byte(a, 0xc0, 0x80*m.cable | 0x40*(m.lever in ('bt', 'off')))
        elif a == 0x80651c:
            self.byte(a, 0x10, 0x10*m.charged)
        elif a == 0x806524:
            self.byte(a, 0x40, 0x40*(m.lever in ('on', 'off')))

    def byte(self, a, mask, value):
        self.m.u.mem_write(a+1, bytes([self.m.u.mem_read(a+1, 1)[0] & ~mask | value]))


class Radio:
    """Clock, events and packet buffers. The other side of the air is `peer`."""
    TICK = 16                                   # steps of the model per tick of 312.5 us

    def __init__(self, m, peer):
        self.m, self.peer, self.time, self.bits, self.reads, self.halts, self.sending, self.phase = m, peer, 0, 0, 0, 0, None, 0
        self.phases, self.dozes, self.offs, self.touch, self.steady, self.drift, self.dozed = [], [], [], None, 200, 100, 0
        m.hook(UC_HOOK_MEM_READ, self.read, 0x801448, 0x82a0ff)
        m.hook(UC_HOOK_MEM_WRITE, self.clear, 0x826028, 0x82602b)
        m.hook(UC_HOOK_MEM_WRITE, self.slot, 0x826010, 0x826013)
        m.at('radio_halt', self.halt)

    @property
    def now(self):
        return self.time//self.TICK

    def deliver(self, header, body):
        m = self.m
        # Measured: with every long pause it moves by about 100 us, always the same way.
        self.steady = (self.steady-self.drift*(len(self.dozes) > self.dozed)+random.randint(-9, 9)) % 625
        self.dozed = len(self.dozes)
        self.phase = (self.steady-994) % 625+625*random.randrange(100)
        self.phases = (self.phases+[(self.phase+994) % 625])[-9:]
        m.put(0x82a044, header)
        m.u.mem_write(0x826400, body.ljust(40, b'\0'))
        m.put(0x82a018, 0xaa)
        self.bits |= 0x4010

    def slot(self, a, value):
        rested = len(self.dozes) > self.dozed
        off = (value-self.steady+rested*self.drift+312) % 625-312      # from the middle of the slot
        assert not self.phases or value in (0, 312) or abs(off) < 160 or getattr(self.peer, 'moved', False), \
            'the next packet would meet the edge of a slot'
        if rested:
            self.offs.append(off)

    def clear(self, a, value):
        self.bits &= ~(value >> 16)

    def halt(self):
        assert self.m.word(0x800040) >> 23 & 1 and not self.m.word(0x826028) & 1, 'nothing would wake the processor'
        assert self.now % 4 != 3, 'an event this close to the halt hangs the real chip'
        self.time = (self.time//64+1)*64
        self.halts += 1

    def doze(self):
        """The oscillator stands still, the clock goes on, the timer or a pin ends it."""
        m = self.m
        assert m.word(0x826020) & 0x20 and not m.word(0x826028) & 0x20, 'the timer would not wake the processor'
        assert not m.word(0x82a000) & 0x110, 'the radio is still at work'
        assert m.word(0x800024) & 0x555 == 0x555 and m.word(0x800008) & 1, 'lights or ADC still have a clock'
        assert m.word(0x806548) & 0xfe00ff == 0xfe00ff and not m.word(0x806524) & 63, 'a key would not wake it'
        length = 8*(m.word(0x8260a0) & 0x3fff)
        assert 0 < length < 4000, 'the watchdog would bite'
        pressed = None
        if self.touch and self.touch[0] < length:           # a key goes down meanwhile
            (pressed, m.down), self.touch = self.touch, None
        else:
            self.bits |= 0x20
        self.time += self.TICK*((length if pressed is None else pressed)+29)
        self.dozes.append(length)

    def read(self, a, value):
        m = self.m
        if a in (0x82601c, 0x82602c):
            self.time += 1
        if a == 0x826010:                       # only the low half is the phase
            m.put(a, 0xa5a50000 | self.phase)
        elif a == 0x82601c:                     # now and then the counter is caught while it changes
            self.reads += 1
            m.put(a, (self.now ^ (0 if self.reads % 97 else 0x100)) & 0xfffffff)
        elif a == 0x82602c:
            self.air()
            m.put(a, (self.bits | 1 << self.now % 4) & ~(m.word(0x826028) & 0x7fdf) & 0x7fff | (m.word(0x826020) & 0x20) << 10)
        elif a == 0x801448:
            m.put(a, 500 << 16)

    def air(self):
        m, control = self.m, self.m.word(0x82a000)
        listening = control & 0x100 and not control & 0x10
        if control & 0x100 and control & 0x10:
            if self.sending is None:
                self.sending = self.now
            if self.now-self.sending >= 1:
                self.sending = None
                self.bits |= 0x40
                access, header = m.word(0x82a014), m.word(0x82a040)
                size = header >> 8 & 63 if access == 0x8e89bed6 else header >> 24 & 31
                self.peer.heard(access, header, bytes(m.u.mem_read(0x826200, size)), self.now)
            return
        self.sending = None
        if listening:
            packet = self.peer.talk(m.word(0x82a014), m.word(0x82a01c) & 0xffffff, control >> 16 & 63,
                                    m.word(0x801490) & 127, self.now)
            if packet:
                self.deliver(*packet)


class Nobody:
    def heard(self, *a): pass
    def talk(self, *a): return None


class Machine:
    def __init__(self, image, symbols, store=None, cable=True, lever='on', peer=None, settings=None):
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u.ctl_set_cpu_model(UC_CPU_ARM_926)
        for start, size in ((0, 0x40000), (0x400000, 0x10000), (0x800000, 0x10000), (0x826000, 0x5000), (0x840000, 0x1000)):
            u.mem_map(start, size)
        u.mem_write(0x400000, b'\xa5'*0x8000)
        if LOADER.is_file():
            u.mem_write(0, LOADER.read_bytes())
        u.mem_write(0x2000, image[0x2000:])
        self.sym, self.state, self.halts, self.on_halt = symbols, None, [], None
        self.down, self.cable, self.charged, self.lever, self.adc = set(), cable, True, lever, 926
        self.flash = Flash(self, store, settings)
        self.log, self.ms, self.peer = [], 0, peer or Nobody()
        u.hook_add(UC_HOOK_CODE, self.loader, begin=0, end=0x2021)
        for name, what in (('frame_start', self.frame), ('cpu_halt', self.halt), ('loader_reset', self.reset),
                           ('pump_start', self.pump)):
            self.at(name, what)

    def hook(self, kind, f, begin, end):
        self.u.hook_add(kind, lambda u, access, a, size, value, x: f(a, value), begin=begin, end=end)

    def at(self, name, f):
        if name in self.sym:
            a = self.sym[name] & ~1
            self.u.hook_add(UC_HOOK_CODE, lambda *x: f(), begin=a, end=a)

    def word(self, a):
        return struct.unpack('<I', self.u.mem_read(a, 4))[0]

    def put(self, a, value):
        self.u.mem_write(a, struct.pack('<I', value))

    def get(self, name, size=1):
        return int.from_bytes(self.u.mem_read(self.sym[name], size), 'little')

    def store(self):
        return bytes(self.u.mem_read(STORE, END-STORE))

    # --- where the program is ---------------------------------------------------

    def loader(self, u, a, size, x):
        if a == 0x1358:
            self.state = 'loader'
        elif a == 0x2020 and self.state is None:
            for reg, v in ENTRY.items():
                self.put(reg, v)
            self.usb, self.radio = Usb(self), Radio(self, self.peer)
            Pins(self)
            self.hook(UC_HOOK_MEM_READ, self.battery, 0x806704, 0x806707)
            self.hook(UC_HOOK_MEM_READ, lambda a, v: self.put(a, 0x100*(self.word(0x806700) & 5 == 5)), 0x800048, 0x80004b)
            self.state = 'application'
        elif self.state in (None, 'loader') or a == 0x2020 and self.state == 'application':
            return
        else:
            raise AssertionError('returned into the loader')
        u.emu_stop()

    def battery(self, a, value):
        assert self.word(0x806700) & 5 == 5, 'battery read while its converter is off'
        self.put(a, self.adc+random.getrandbits(1))     # its noise feeds the random numbers

    def frame(self):
        self.state = 'running'
        self.u.emu_stop()

    def reset(self):
        self.state = 'reset'
        self.u.emu_stop()

    def halt(self):
        """Note what could wake it, then behave as if it did."""
        self.halts.append({r: self.word(r) for r in (0x800000, 0x800040, 0x806524, 0x806540, 0x806548)})
        self.put(0x800004, 0)
        if self.word(0x800040) >> 23 & 1:       # between two events
            assert self.halts.pop()[0x800000] == 0x130 and self.word(0x800040) >> 9 & 1
            return self.radio.doze()
        assert len(self.halts) <= 20, 'sleep loop'
        if self.on_halt:
            self.on_halt()

    def cold(self):
        if not LOADER.is_file():  # model the handoff without proprietary code
            self.u.reg_write(UC_ARM_REG_PC, 0x2020)
        for _ in range(2):
            self.u.emu_start(self.u.reg_read(UC_ARM_REG_PC) if self.state or not LOADER.is_file() else 0, 0x3fffc, count=5000000)
        return self.state

    def loop(self, n=1):
        """Passes of the main loop, a millisecond of radio time each."""
        for _ in range(n):
            assert self.state == 'running', self.state
            self.radio.time += 51
            self.state = 'stopped'
            self.u.emu_start((self.u.reg_read(UC_ARM_REG_PC)+2) | 1, 0x3fffc, count=80000000)

    # --- the computer on the cable ------------------------------------------------

    def setup(self, raw, data=b''):
        usb = self.usb
        usb.stall, usb.rx = False, bytearray(raw)
        usb.csr[0] |= 1
        usb.tx |= 1
        self.loop(2)
        if usb.stall:
            usb.csr[0] = 0
            return None
        if not raw[0] & 128 and data:
            usb.rx = bytearray(data)
            usb.csr[0] |= 1
            usb.tx |= 1
            self.loop(2)
        out = b''
        while True:
            assert usb.sent[0] is not None, 'no control reply'
            out += usb.sent[0]
            done = usb.done
            assert raw[0] & 128 or usb.flushed, 'status stage without flush'
            usb.flushed, usb.sent[0] = False, None
            if out or raw[0] & 128:
                usb.csr[0] &= ~2                # stays set after an empty packet on the real chip
            usb.tx |= 1
            if done:
                return out
            self.loop(2)

    def req(self, kind, request, value=0, index=0, length=0, data=b''):
        return self.setup(struct.pack('<BBHHH', kind, request, value, index, length), data)

    # String requests as (index, length): this Mac, and Windows.
    MAC, WINDOWS = [(2, 2), (2, 24), (1, 2), (1, 8), (3, 2), (3, 28)], [(0, 255), (2, 255), (0, 4), (2, 255)]

    def connect(self, mac=True):
        self.usb.bus |= 4
        self.loop(2)
        dev = self.req(0x80, 6, 0x100, length=64)
        self.req(0, 5, 7)
        cfg = self.req(0x80, 6, 0x200, length=255)
        for i, n in self.MAC if mac else self.WINDOWS:
            self.req(0x80, 6, 0x300+i, 0x409 if i else 0, n)
        self.req(0, 9, 1)
        reports = [self.req(0x81, 6, 0x2200, i, 255) for i in range(3)]
        self.loop(2)
        return dev, cfg, reports

    def collect(self):
        for ep in (1, 2):
            if self.usb.sent[ep] is not None:
                self.log.append((self.ms, ep, self.usb.sent[ep]))
                self.usb.sent[ep], self.usb.csr[ep] = None, 0

    def pump(self):
        """The firmware waits inside QMK. The computer goes on polling."""
        self.collect()
        self.usb.bus |= 8
        self.ms += 1

    def run(self, ms, *keys):
        start, self.down = len(self.log), set(keys)
        for _ in range(ms):
            self.usb.bus |= 8
            self.ms += 1
            self.loop()
            self.collect()
        return [(ep, data) for _, ep, data in self.log[start:]]

    def tap(self, *keys, ms=4, after=6):
        return self.run(ms, *keys)+self.run(after)

    def raw(self, *args):
        self.req(0x21, 9, 0x200, 2, 32, bytes(args).ljust(32, b'\0'))
        self.loop(2)
        out, self.usb.sent[3], self.usb.csr[3] = self.usb.sent[3], None, 0
        return out

    def usb_send(self, dev, msg, retries=1):    # the interface of Vial
        reply = self.raw(*msg)
        assert reply is not None, f'no reply to {msg.hex()}'
        return reply


def boot(folder, **k):
    import json
    m = Machine((folder/'flow84.bin').read_bytes(), json.loads((folder/'flow84.json').read_text())['symbols'], **k)
    assert m.cold() == 'running', m.state
    return m
