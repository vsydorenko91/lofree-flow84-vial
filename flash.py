"""Everything that touches the keyboard. It has to be on the cable, except for watch.

    python flash.py install [--profile FILE]    out/flow84.bin, the settings are carried over
    python flash.py backup FILE                 settings as a .vil, which the Vial app opens too
    python flash.py restore FILE
    python flash.py report                      the last time on Bluetooth, the battery
    python flash.py watch                       the same live over the air, from this Mac
    python flash.py trial                       the trial image for two and a half minutes, then install
    python flash.py loader                      only start the update loader
    python flash.py stock                       back to the firmware of Lofree

A copy of the settings is left in local/profiles before every installation."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
import time

import container
from container import FlashError

ROOT = Path(__file__).resolve().parent
OURS, LOFREE, LOADER = (0x1209, 0x0002), (0x05ac, 0x024f), (0x3554, 0xf800)
UID = int.from_bytes(b'FLOW84Q\x01', 'little')
HOSTS = 'auto', 'windows', 'mac'
LAMPS = 'charging', 'cable', 'off'          # when the front lamp is on
PLACES = ('-', 'loop', 'event', 'advert', 'rest', 'rested', 'doze', 'slow clock', 'halt', 'awake', 'fast clock', 'dozed',
          'keys', 'ticks', 'flash', 'adc on', 'adc off', 'nap', 'link', 'planned')
WHY = 'on air', 'fell asleep', 'cable or lever', 'never on air', 'the radio did not start'


def packet(*a):
    return bytes(a).ljust(32, b'\0')


def find(ids, page):
    import hid
    found = {d['path']: d for d in hid.enumerate(*ids) if d['usage_page'] == page and (page == 0xff60 or d['usage'] == 2)
             and (ids != OURS or d['product_string'] == 'Flow84 Vial')
             and (ids != LOFREE or d['product_string'] == 'Flow84@Lofree')}
    if len(found) > 1:
        raise FlashError('more than one keyboard, unplug the others')
    return next(iter(found), None)


def wait(ids, page, seconds=20):
    end = time.monotonic()+seconds
    while time.monotonic() < end:
        path = find(ids, page)
        if path:
            return path
        time.sleep(.2)
    raise FlashError(f'USB {ids[0]:04x}:{ids[1]:04x} did not appear')


def opened(path):
    """hidapi takes a device away from macOS unless it is told not to. A mouse would stop with that."""
    import ctypes
    import hid
    if sys.platform == 'darwin':
        ctypes.CDLL(hid.__file__).hid_darwin_set_open_exclusive(0)
    device = hid.device()
    device.open_path(path)
    return device


class Port:
    """An open HID interface."""
    def __init__(self, path):
        self.device = opened(path)

    def __enter__(self): return self
    def __exit__(self, *a): self.device.close()

    def send(self, report):
        if self.device.write(report) != len(report):
            raise FlashError('short write')

    def receive(self, deadline):
        data = bytes(self.device.read(4096, max(1, int((deadline-time.monotonic())*1000))))
        if not data:
            raise FlashError('no answer')
        return data

    def ask(self, request):
        self.send(b'\0'+request)
        return self.receive(time.monotonic()+3)


# --- settings ----------------------------------------------------------------------

def check(profile):
    if profile.get('uid') != UID or len(profile['layout']) != 8:
        raise ValueError('these settings belong to another keyboard')


def keyboard(ask):
    import vial
    k = vial.load()(None, lambda dev, msg, retries=1: ask(bytes(msg).ljust(32, b'\0')))
    k.reload()
    if k.keyboard_id != UID:
        raise FlashError('another keyboard')
    return k


def extras(ask):
    """What Vial does not put into its file."""
    get = lambda i, n=1: list(ask(packet(8, i))[2:2+n])
    timeout, host, lamp, strip = ask(packet(8, 0, 0x45))[3:7]
    return dict(backlight=get(9)[0], breathing=get(10)[0], side_effect=get(0x81)[0], side_value=get(0x80)[0],
                side_speed=get(0x82)[0], side_color=get(0x83, 2), light_seconds=timeout, host=HOSTS[host], lamp=LAMPS[lamp] if lamp < len(LAMPS) else LAMPS[0], strip_on_air=strip)


def set_extras(ask, e):
    for i, value in ((9, [e['backlight']]), (10, [e['breathing']]), (0x81, [e['side_effect']]),
                     (0x80, [e['side_value']]), (0x83, e['side_color']), (0x82, [e['side_speed']])):
        ask(packet(7, i, *value))
    ask(packet(7, 0, 0x45, e['light_seconds'], HOSTS.index(e['host']), LAMPS.index(e['lamp']), e['strip_on_air']))


def backup(ask):
    read = lambda: json.loads(keyboard(ask).save_layout()) | dict(flow84=extras(ask))
    first = read()
    if first != read():
        raise FlashError('two reads differ, try again')
    return first


def restore(ask, profile):
    """Write, wait until it is in the flash, read back."""
    check(profile)
    if 'flow84' in profile:                 # older files do not know the last two
        profile = profile | dict(flow84=dict(lamp=LAMPS[0], strip_on_air=0) | profile['flow84'])
    k = keyboard(ask)
    if profile['macro'] != json.loads(k.save_layout())['macro'] and k.get_unlock_status() != 1:
        print('Hold Esc and Enter for five seconds to allow changing macros.', flush=True)
        k.unlock_start()
        end = time.monotonic()+60
        while not k.unlock_poll()[0]:
            if time.monotonic() > end:
                k.lock()
                raise FlashError('not unlocked')
            time.sleep(.2)
    k.restore_layout(json.dumps(profile).encode())
    if 'flow84' in profile:
        set_extras(ask, profile['flow84'])
    k.lock()
    end = time.monotonic()+15
    while not ask(packet(8, 0, 0x42))[10]:
        if time.monotonic() > end:
            raise FlashError('the keyboard did not save. Is a key held down?')
        time.sleep(.1)
    now = backup(ask)
    different = [part for part in now if part in profile and now[part] != profile[part]]
    if different:
        raise FlashError(f'reads back differently: {different}')


def upgrade(profile):
    """New keys of this release on places that the profile leaves free: Fn+4 Bolt, Fn+5 the own receiver."""
    for layer in profile['layout'][1], profile['layout'][3]:
        for column, key in ((4, 'USER08'), (5, 'USER07')):
            if layer[1][column] in ('KC_TRNS', 'USER07', 'USER08'):
                layer[1][column] = key


def store(path, profile):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('x') as f:               # never replaces a file
        json.dump(profile, f, indent=1)


# --- installation ----------------------------------------------------------------------

def loader(forever=False):
    if find(LOADER, 0xff02):
        if find(OURS, 0xff60) or find(LOFREE, 0xff02):
            raise FlashError('disconnect other keyboards and loaders')
        return
    if find(OURS, 0xff60) and find(LOFREE, 0xff02):
        raise FlashError('disconnect other keyboards')
    if find(OURS, 0xff60):
        with Port(find(OURS, 0xff60)) as p:
            p.send(b'\0'+packet(0x0b, *b'F84', forever))
    elif find(LOFREE, 0xff02):
        with Port(find(LOFREE, 0xff02)) as p:
            p.send(container.ENTER_LOADER)
    else:
        raise FlashError('no keyboard on the cable, or its lever is at BT')
    wait(LOADER, 0xff02)
    time.sleep(1)


def write(image, forever=False):
    reports = list(container.upgrade_reports(image))
    loader(forever)
    with Port(find(LOADER, 0xff02)) as p:
        if bytes(p.device.get_report_descriptor()) != container.BOOT_DESCRIPTOR:
            raise FlashError('this is not the known loader')
        container.upload(p, reports, emit=lambda s: print(s, flush=True))


def install(image, profile=None):
    check(profile) if profile else None
    if not profile and find(OURS, 0xff60):
        with Port(find(OURS, 0xff60)) as p:
            profile = backup(p.ask)
    if profile:
        path = ROOT/'local/profiles'/time.strftime('%Y%m%d-%H%M%S.vil')
        store(path, profile)
        print('settings saved to', path.relative_to(ROOT))
        upgrade(profile)
    write(image)
    path=wait(OURS, 0xff60)
    time.sleep(1)
    with Port(path) as p:
        if profile:
            restore(p.ask, profile)
            print('settings restored and verified')
        state = p.ask(packet(8, 0, 0x42))
        print('running;', 'the pairings were kept' if state[12] else 'nothing was paired before')


# --- how Bluetooth is doing ----------------------------------------------------------------

def readable(data):
    why, slot, battery, restarts, ms, events, halted, dozed, missed, skipped, interval, latency = struct.unpack_from('<4B2I6H', data)
    return dict(state=WHY[why], seconds=ms//1000, slot=(slot & 15)+1, paired=slot >> 4 & 1, connected=slot >> 5 & 1,
                ready=slot >> 6 & 1, code=slot >> 7, events=events, missed=missed, late=skipped,
                halted=f'{halted/1000:.0%}', deep_sleep=f'{dozed/1000:.0%}', interval=interval*1.25, latency=latency, battery=battery,
                last_reasons=[hex(r) for r in data[24:27]], started_after=data[27]/10, unplanned_restarts=restarts)


def box(ask):
    count, ms, clock, *places = struct.unpack('<3I16B', ask(packet(8, 0, 0x4a))[3:31])
    if not count:
        return 'no hang since the power came'
    return f'{count} hangs, the last after {ms/1000:.0f} s at: '+' > '.join(PLACES[p] if p < len(PLACES) else str(p) for p in places)


def report(ask):
    print(readable(ask(packet(8, 0, 0x47))[3:31]))
    state = ask(packet(8, 0, 0x42))
    print('the two times before it:', *(WHY[w] if w < len(WHY) else '-' for w in state[13:15]))
    print('black box:', box(ask))
    history = [v for at in range(0, 48, 14) for v in struct.unpack('<14H', ask(packet(8, 0, 0x49, at))[4:32])][:48]
    while history and not history[0]:
        del history[0]
    print('battery', state[3], '%', round(struct.unpack_from('<H', state, 5)[0]*4.54), 'mV, lever', ('OFF', 'ON', 'BT')[state[7]])
    print('every 15 minutes without the cable, mV:', *(round(v*4.54) if v else '|' for v in history))


def watch(seconds=1200, every=3):
    from CoreBluetooth import CBUUID, CBCentralManager
    from Foundation import NSDate, NSObject, NSRunLoop
    import objc
    uuid = CBUUID.UUIDWithString_

    class Watch(NSObject):
        def init(self):
            self = objc.super(Watch, self).init()
            self.p = self.c = None
            self.m = CBCentralManager.alloc().initWithDelegate_queue_(self, None)
            return self

        def look(self):
            if self.m.state() != 5:
                return
            if self.c is not None and self.p.state() == 2:
                self.p.readValueForCharacteristic_(self.c)
                return
            for p in self.m.retrieveConnectedPeripheralsWithServices_([uuid('180A'), uuid('180F')]):
                if 'Flow84' in str(p.name()) and p.state() == 0:
                    self.p = p
                    p.setDelegate_(self)
                    self.m.connectPeripheral_options_(p, None)

        def centralManagerDidUpdateState_(self, m): pass
        def centralManager_didConnectPeripheral_(self, m, p): p.discoverServices_([uuid('180A')])

        def centralManager_didDisconnectPeripheral_error_(self, m, p, e):
            say('gone', e and e.localizedDescription())
            self.p = self.c = None

        def peripheral_didDiscoverServices_(self, p, e):
            for s in p.services() or []:
                p.discoverCharacteristics_forService_([uuid('2A28')], s)

        def peripheral_didDiscoverCharacteristicsForService_error_(self, p, s, e):
            for c in s.characteristics():
                self.c = c

        def peripheral_didUpdateValueForCharacteristic_error_(self, p, c, e):
            say(e.localizedDescription() if e else readable(bytes.fromhex(bytes(c.value()).decode())))

    def say(*a): print(time.strftime('%H:%M:%S'), *a, flush=True)
    w, end = Watch.alloc().init(), time.monotonic()+seconds
    while time.monotonic() < end:
        w.look()
        NSRunLoop.currentRunLoop().runUntilDate_(NSDate.dateWithTimeIntervalSinceNow_(every))


def trial(release, image):
    """The keyboard leaves USB when it is told to, and any end of the trial is the update loader."""
    import asyncio
    from bleak import BleakClient, BleakScanner
    with Port(find(OURS, 0xff60)) as p:
        profile = backup(p.ask)
    store(ROOT/'local/profiles'/time.strftime('%Y%m%d-%H%M%S-trial.vil'), profile)
    write(image)
    with Port(wait(OURS, 0xff60)) as p:
        print('state on USB', bytes(p.ask(packet(8, 0, 0x42)))[3:13].hex())
        report(p.ask)
        p.send(b'\0'+packet(7, 0, 0x47))
    start = time.monotonic()
    say = lambda *a: print(f'{time.monotonic()-start:5.1f} s', *a, flush=True)

    async def air():
        device = await BleakScanner.find_device_by_name('Flow84 Vial', timeout=20)
        say('found', device)
        if not device:
            return
        client = BleakClient(device, timeout=15)
        await client.connect()
        say('connected, services', [s.uuid[4:8] for s in client.services])
        for _ in range(15):
            await asyncio.sleep(2)
            if not client.is_connected:
                break
            say(readable(bytes.fromhex((await client.read_gatt_char('2a28')).decode())))
        say('still connected', client.is_connected)
        await client.disconnect()
    try:
        asyncio.run(air())
    except Exception as e:
        say(type(e).__name__, e)
    wait(LOADER, 0xff02, 170)
    say('the loader is back')
    time.sleep(1)
    install(release, profile)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('what', choices='install backup restore report watch trial loader stock'.split())
    p.add_argument('file', type=Path, nargs='?')
    p.add_argument('--profile', type=Path)
    a = p.parse_args()
    image = ROOT/'out/flow84.bin'
    if a.what in ('backup', 'restore') and not a.file:
        p.error('name a file')
    if a.what == 'install':
        install(image.read_bytes(), json.loads(a.profile.read_text()) if a.profile else None)
    elif a.what == 'trial':
        trial(image.read_bytes(), (ROOT/'out/trial/flow84.bin').read_bytes())
    elif a.what == 'watch':
        watch()
    elif a.what == 'loader':
        loader()
    elif a.what == 'stock':
        stock = container.STOCK.read_bytes()
        if hashlib.sha256(stock).hexdigest() != container.STOCK_SHA:
            raise FlashError('unexpected stock firmware')
        write(stock, forever=True)
    else:
        path = find(OURS, 0xff60)
        if not path:
            raise FlashError('no keyboard on the cable, or its lever is at BT')
        with Port(path) as port:
            if a.what == 'backup':
                store(a.file, backup(port.ask))
            elif a.what == 'restore':
                restore(port.ask, json.loads(a.file.read_text()))
            else:
                report(port.ask)


if __name__ == '__main__':
    try:
        main()
    except (FlashError, ValueError, OSError) as e:
        sys.exit(f'STOPPED: {e}')
