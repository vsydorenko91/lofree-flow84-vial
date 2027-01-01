"""Pair the keyboard with a Logi Bolt receiver. One Flow84 on the cable and one receiver, both on this computer.

    python tools/bolt.py pair           shows a code to type on the keyboard
    python tools/bolt.py check          connects with the cable on and sends two harmless keys (macOS)
    python tools/bolt.py watch          the radio of the keyboard while it types through the receiver
    python tools/bolt.py slots          what the receiver knows
    python tools/bolt.py clean SLOT     removes the record of a Flow84 that is not connected

The firmware of the receiver is never touched and other devices keep their places. Close Options+, OpenLogi and
Solaar first. The messages are HID++ 1.0, as in Solaar."""
from contextlib import contextmanager
from pathlib import Path
import struct
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import flash
from flash import OURS, packet

NAME, PRODUCT = 'Flow84 Vial', '4684'           # the product is the one in the PnP ID of this channel
RECEIVER = 0x046d, 0xc548
CODE_SECONDS = 25


def ok(reply):
    if not isinstance(reply, bytes):
        raise RuntimeError(f'the receiver answered {reply}')
    return reply


class Bolt:
    def __init__(self):
        import hid
        found = {d['path'] for d in hid.enumerate(*RECEIVER) if d['usage_page'] == 0xff00 and d['usage'] == 1}
        if len(found) != 1:
            raise RuntimeError('connect exactly one Bolt receiver')
        self.d, self.notes = flash.opened(found.pop()), []

    def close(self): self.d.close()

    def read(self, wait): return bytes(self.d.read(64, max(1, int(wait*1000)))) or None

    def ask(self, sub, register, *p, long=False):
        self.d.write(bytes([0x11 if long else 0x10, 0xff, sub, register, *p]).ljust(20 if long else 7, b'\0'))
        end = time.monotonic()+1.5
        while time.monotonic() < end:
            r = self.read(.3)
            if not r:
                continue
            if r[1:5] == bytes([0xff, 0x8f, sub, register]):
                return 'error', r[5]
            if r[1:4] == bytes([0xff, sub, register]):
                return r[4:]
            self.notes.append(r)
        return 'silence', 0

    def flags(self): return ok(self.ask(0x81, 0x00))
    def set_flags(self, f): ok(self.ask(0x80, 0x00, *f))
    def discover(self, on, seconds=0): return self.ask(0x80, 0xc0, seconds, 1 if on else 2)

    def events(self, seconds):
        end = time.monotonic()+seconds
        while time.monotonic() < end:
            r = self.notes.pop(0) if self.notes else self.read(.2)
            if r and len(r) >= 7 and r[1] == 0xff:
                yield r[2], r[3:]

    def slots(self):
        out = {}
        for n in range(1, 7):
            i = self.ask(0x83, 0xb5, 0x50+n)
            if i == ('error', 8):               # empty
                continue
            i, name = ok(i), ok(self.ask(0x83, 0xb5, 0x60+n, 1))
            out[n] = dict(name=name[3:3+name[2]].decode('latin1'), product=i[2:4][::-1].hex(), kind=i[1] & 15,
                          online=not i[1] & 0x40)
        return out


def ours(row): return row['name'] == NAME
def good(row): return ours(row) and row['product'] == PRODUCT and row['kind'] == 1


@contextmanager
def listening():
    """Notifications on, and at the end everything as before."""
    b = Bolt()
    try:
        flags, before = b.flags(), b.slots()
        try:
            b.set_flags(bytes([flags[0], flags[1] | 9, flags[2]]))
            yield b, before
        finally:
            b.discover(False)
            b.set_flags(flags)
            after = b.slots()
            for n, row in before.items():
                if n not in after or any(after[n][k] != row[k] for k in ('name', 'product', 'kind')) and not ours(row):
                    raise RuntimeError(f'slot {n} of the receiver has changed')
    finally:
        b.close()


def keyboard():
    path = flash.find(OURS, 0xff60)
    if not path:
        raise RuntimeError('no keyboard on the cable, or its lever is at BT')
    return flash.Port(path)


def start(p):
    """Puts the keyboard on air for a new receiver, returns its address there."""
    s = p.ask(packet(8, 0, 0x4c))
    if s[4] != 4 or not any(s[5:8]):
        raise RuntimeError('install a firmware with Bolt first, and use the keyboard without the cable once')
    bonded = s[9]
    p.send(b'\0'+packet(7, 0, 0x4c, 0x85 if bonded else 0x84))
    return bytes([s[3]+(1 if bonded else 0) & 255, *s[4:9]])           # a new bond has a new address


def discover(b, address):
    b.notes.clear()
    ok(b.discover(True, 25))
    seen, named = set(), set()
    for kind, p in b.events(22):
        if kind != 0x4f or len(p) != 17:
            continue
        if p[2] == 0 and p[7:13] == address and p[4] == 1 and p[15] == 1 and p[5:7] == bytes.fromhex(PRODUCT)[::-1]:
            seen.add(p[:2])
        elif p[2] == 1 and p[4:4+p[3]] == NAME.encode():
            named.add(p[:2])
        if seen & named:
            return
    raise RuntimeError('the receiver does not see the keyboard')


def show(code):
    """The code in the terminal, on a Mac also in a window."""
    import subprocess
    if len(code) != 6 or not code.isdigit():
        raise ValueError('not a code')
    code = code.decode()
    print(f'\n    Type {code} on the number row of the Flow84, then Enter. {CODE_SECONDS} seconds.\n', flush=True)
    if sys.platform != 'darwin':
        return None
    p = subprocess.Popen(['osascript', '-'], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    p.stdin.write(f'activate\ndisplay dialog "{code}\\n\\nType it on the number row of the Flow84, then Enter." '
                  f'with title "Flow84 · Logi Bolt" buttons {{"Hide"}} giving up after {CODE_SECONDS}\n'.encode())
    p.stdin.close()
    return p


def join(b, address):
    window, ended = None, False
    try:
        ok(b.ask(0x82, 0xc1, 1, 0, *address, 1, 20, long=True))
        for kind, p in b.events(48):
            if kind == 0x4d and not window:
                window = show(p[1:7]) or True
            elif kind == 0x54 and p[0]:
                ended = True
                if p[0] != 2 or p[1]:
                    raise RuntimeError('the receiver refused. Was the code right, and typed in time?')
                time.sleep(.6)
                row = b.slots().get(p[8])
                if not row or not good(row):
                    raise RuntimeError(f'unexpected record: {row}')
                return p[8]
        raise RuntimeError('no answer from the receiver')
    finally:
        if hasattr(window, 'poll') and window.poll() is None:
            window.terminate()
            window.wait()
        if not ended:
            b.ask(0x82, 0xc1, 2, 0, *bytes(8), long=True)


def report():
    print('back on USB...', flush=True)
    time.sleep(2)
    with flash.Port(flash.wait(OURS, 0xff60, 72)) as p:
        time.sleep(.5)
        s, a = p.ask(packet(8, 0, 0x4c)), p.ask(packet(8, 0, 0x4f))[3:31]
        state = dict(bond=s[9], encrypted=s[15], subscribed=s[16], errors=a[1], why=a[2])
        if not all((s[9], s[15])):
            print('last requests', [(hex(o), h) for o, h in zip(a[6:26:2], a[7:26:2]) if o])
        return state


def pair():
    with listening() as (b, before):
        if len(before) >= 6:
            raise RuntimeError('all six slots of the receiver are taken')
        with keyboard() as p:
            address = start(p)
        try:
            discover(b, address)
            slot = join(b, address)
        finally:
            state = report()
    if not (state['bond'] and state['encrypted'] and state['subscribed']):
        raise RuntimeError(f'the keyboard did not finish: {state}')
    print(f'Paired, slot {slot} of the receiver. Lever to BT, tap Fn + 4.')
    for n, row in before.items():
        if ours(row) and n != slot:
            print(f'Slot {n} has an older Flow84. To remove it: python tools/bolt.py clean {n}')


def check():
    import ctypes
    import hid
    pressed = lambda: False
    if sys.platform == 'darwin':
        graphics = ctypes.CDLL('/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics')
        graphics.CGEventSourceKeyState.restype = ctypes.c_bool
        pressed = lambda: graphics.CGEventSourceKeyState(1, 0x4f)       # F18
    media = flash.opened(next(d['path'] for d in hid.enumerate(*RECEIVER) if (d['usage_page'], d['usage']) == (1, 2)))
    media.set_nonblocking(1)
    keys, reports, battery = [pressed()], 0, None
    with listening() as (b, before):
        slots = [n for n, row in before.items() if good(row)]
        with keyboard() as p:
            p.send(b'\0'+packet(7, 0, 0x4c, 0x86))
        begun = look = time.monotonic()
        asked = 0
        while time.monotonic()-begun < 75:
            if pressed() != keys[-1]:
                keys.append(not keys[-1])
            r = media.read(64)
            reports += bool(r and r[0] == 3)
            r = b.read(.02)
            if r and r[1] in slots and r[2] == 0x41:
                print(f'{time.monotonic()-begun:4.1f} s', 'gone' if r[4] & 0x40 else 'connected', f'slot {r[1]}', flush=True)
                if not r[4] & 0x40:
                    asked = time.monotonic()+1
            if asked and time.monotonic() > asked:          # HID++ 2.0: where is the battery, and its state
                asked = 0
                battery = ask_battery(b, slots[0])
            if time.monotonic()-look > 3:
                look = time.monotonic()
                if flash.find(OURS, 0xff60):
                    break
    media.close()
    print('media reports', reports, '· presses of F18 seen by macOS', keys.count(True), '· battery', battery)
    print(report())


def hidpp(b, slot, seconds=2):
    """HID++ 2.0 to a device behind the receiver."""
    def ask(feature, function, *p):
        b.d.write(bytes([0x11, slot, feature, function << 4 | 0xa, *p]).ljust(20, b'\0'))
        end = time.monotonic()+seconds
        while time.monotonic() < end:
            r = b.read(.1)
            if r and r[1:4] == bytes([slot, feature, function << 4 | 0xa]):
                return r[4:]
            if r and r[1:4] == bytes([slot, 0xff, feature]) or r and r[1:4] == bytes([slot, 0x8f, feature]):
                return None
    return ask


def counters(data):
    *n, silent, moved, wait = struct.unpack('<6HBbH', data)
    return dict(zip(('bad', 'updates', 'late_updates', 'maps', 'searches', 'found'), n), silent=silent, moved=moved, wait_ms=round(wait*.3125))


def watch():
    b = Bolt()
    try:
        slot = next((n for n, row in b.slots().items() if good(row) and row['online']), None)
        if not slot:
            raise RuntimeError('the keyboard is not connected to this receiver')
        ask = hidpp(b, slot)
        where = ask(0, 0, 0xf8, 0x40)
        if not where or not where[0]:
            raise RuntimeError('this firmware cannot tell')
        while True:
            parts = ask(where[0], 0, 0), ask(where[0], 0, 1), ask(where[0], 1)
            print(time.strftime('%X'), {**flash.readable(parts[0]+parts[1][:12]), **counters(parts[2])} if all(parts) else 'no answer', flush=True)
            time.sleep(5)
    except KeyboardInterrupt:
        pass
    finally:
        b.close()


def ask_battery(b, slot):
    ask = hidpp(b, slot)
    where = ask(0, 0, 0x10, 0x04)
    if not where or not where[0]:
        return 'not known to the keyboard'
    s = ask(where[0], 1)
    return s and f'{s[0]} %, ' + {0: 'on battery', 1: 'charging', 3: 'full'}.get(s[2], '?')


def slots():
    b = Bolt()
    try:
        for n, row in b.slots().items():
            print(n, row)
    finally:
        b.close()


def clean(slot):
    b = Bolt()
    try:
        row = b.slots().get(slot)
        if not row or not ours(row) or row['online']:
            raise RuntimeError(f'slot {slot} is not a disconnected Flow84: {row}')
        ok(b.ask(0x82, 0xc1, 3, slot, long=True))
        time.sleep(.5)
        if slot in b.slots():
            raise RuntimeError('it is still there')
        print('removed from slot', slot)
    finally:
        b.close()


if __name__ == '__main__':
    what = sys.argv[1:]
    try:
        if what[:1] == ['clean'] and len(what) == 2 and what[1] in '123456':
            clean(int(what[1]))
        elif len(what) == 1 and what[0] in ('pair', 'check', 'watch', 'slots'):
            globals()[what[0]]()
        else:
            sys.exit(__doc__)
    except (RuntimeError, ValueError, OSError, flash.FlashError) as e:
        sys.exit(f'STOPPED: {e}')
