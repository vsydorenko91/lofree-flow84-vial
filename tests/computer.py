"""A computer with Bluetooth on the other side of the model's radio.

Below: the central side of the Link Layer with encryption, written from the specification.
Above: Bumble's host, which discovers, pairs and subscribes as a real one does."""
import asyncio
from collections import deque
import os
import random
import struct
from types import SimpleNamespace

from bumble import hci, ll
from bumble.att import ATT_Error
from bumble.controller import Controller
from bumble.core import UUID
from bumble.device import Device, Peer
from bumble.pairing import PairingConfig, PairingDelegate
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.ciphers.aead import AESCCM

ADVERTISING = 0x8e89bed6
REPORT, PASSKEY = 0x2a4d, 2                     # the first and second are keys and lights; stage of pairing.c


class Central:
    """The peer of chip.Radio, and Bumble's link."""
    ACCESS, CRC = 0x50655e1a, 0x123456
    MAP, HOP, INTERVAL, OFFSET, WINDOW = bytes([0xff, 0, 0xf0, 0xff, 0x1f]), 7, 24, 6, 3

    def __init__(self, timeout=200, restless=0):
        self.timeout, self.restless = timeout, restless         # 10 ms; events between two channel maps
        self.controller, self.later, self.wanted, self.reply = None, deque(), None, None
        self.called, self.adverts, self.directed, self.wrong = False, [], [], 0
        self.reset()

    def reset(self):
        self.due = None
        self.n = self.sn = self.nesn = 0
        self.queue, self.held, self.quiet = [], deque(), False
        self.out = self.polled = self.tx = self.rx = None
        self.more = self.flight = False
        self.map, self.interval, self.changes, self.lose, self.got = self.MAP, self.INTERVAL, {}, set(), []
        self.latency = 0
        self.dead, self.up = False, b''

    # --- on air -------------------------------------------------------------------

    def heard(self, access, header, body, now):
        if access == ADVERTISING:
            if header & 15 == 1:
                self.directed.append((header >> 7 & 1, body))
                if self.wanted and self.due is None and self.called:    # a receiver that answers only to its name
                    header, body = 0, body[:6]
            if header & 15 == 0:
                self.adverts.append(body[:6])
                self.later.append((self.advert, body[:6], body[6:]))
                if self.wanted and self.due is None:
                    request = self.wanted+body[:6]+struct.pack('<I', self.ACCESS)+self.CRC.to_bytes(3, 'little') + \
                        struct.pack('<BHHHH', self.WINDOW, self.OFFSET, self.INTERVAL, 0, self.timeout) + \
                        self.MAP+bytes([self.HOP | 0x20])
                    self.reply = now+1, (0xc5 | len(request) << 8, request)
            return
        if not self.flight:
            self.wrong += 1
            return
        self.flight = False
        if ('tx', self.n) in self.lose:
            return
        kind, nesn, sn = header >> 16 & 3, header >> 18 & 1, header >> 19 & 1
        if nesn != self.sn:
            self.sn, self.out = nesn, None
        if sn == self.nesn:
            self.nesn ^= 1
            if body:
                self.incoming(kind, body)
        if self.more:
            self.reply = now+1, None

    def talk(self, access, crc, channel, frequency, now):
        if self.reply and now > self.reply[0]+2:
            self.reply = None                   # nobody listened
        if self.reply and now >= self.reply[0]:
            packet, self.reply = self.reply[1], None
            if not packet:
                return self.packet()
            self.wanted = None
            self.due, self.n, self.channel = now+4+4*self.OFFSET+5, 0, 0
            self.hop()
            return packet
        if self.due is None or self.dead:
            return None
        while now > self.due+2:
            self.advance()
        if now == self.due and self.polled != self.n:
            on = self.on
            if (channel, access, crc, frequency) != (on, self.ACCESS, self.CRC, (4 if on < 11 else 6)+2*on):
                self.wrong += 1
                return None
            self.polled = self.n
            if ('rx', self.n) not in self.lose:
                return self.packet()

    def packet(self):
        if self.out is None:
            kind, body = self.queue.pop(0) if self.queue else (1, b'')
            if self.tx is not None and body:
                body, self.tx = self.cipher.encrypt(self.nonce(self.tx, 1), body, bytes([kind])), self.tx+1
            self.out = kind, body
        kind, body = self.out
        self.more, self.flight = bool(self.queue), True
        return kind | self.nesn << 2 | self.sn << 3 | self.more << 4 | len(body) << 8, body

    def hop(self):
        self.channel = (self.channel+self.HOP) % 37
        used = [i for i in range(37) if self.map[i//8] >> i % 8 & 1]
        self.on = self.channel if self.channel in used else used[self.channel % len(used)]

    def advance(self):
        self.n = (self.n+1) & 0xffff
        self.due += 4*self.interval
        if self.restless and self.n % self.restless == 0 and not self.changes:
            new = bytearray(random.randbytes(5))
            new[4] &= 0x1f
            new[0] |= 3
            self.remap(bytes(new), 7+self.latency)          # the keyboard may be silent for so long
        for change in self.changes.pop(self.n, []):
            change()
        self.hop()

    def remap(self, new, ahead):
        at = self.n+ahead & 0xffff
        self.queue.append((3, b'\x01'+new+struct.pack('<H', at)))
        self.changes[at] = [lambda: setattr(self, 'map', new)]

    def update(self, interval, latency, timeout, ahead=10, window=2, offset=4, shift=19):
        self.moved = window > 2                 # the keyboard has to try both phases then
        self.latency = latency
        at = self.n+ahead & 0xffff
        self.send(3, struct.pack('<BBHHHHH', 0, window, offset, interval, latency, timeout, at))

        def change():
            self.interval = interval
            self.due += shift
        self.changes[at] = [change]

    # --- encryption ---------------------------------------------------------------

    def nonce(self, n, central):
        return (n | central << 39).to_bytes(5, 'little')+self.iv

    def encrypt(self, request):
        self.request, self.skd, self.iv, self.quiet = request, random.randbytes(8), random.randbytes(4), True
        self.ask = 3, b'\x03'+request.rand+struct.pack('<H', request.ediv)+self.skd+self.iv
        self.queue.append(self.ask)

    def incoming(self, kind, body):
        if self.rx is not None:
            body, self.rx = self.cipher.decrypt(self.nonce(self.rx, 0), body, bytes([kind])), self.rx+1
        self.got.append((kind, body))
        if kind != 3:
            self.later.append((self.data, kind == 2, body))
        elif body[0] == 4:                      # encryption response: the session key
            self.skd, self.iv = self.skd+body[1:9], self.iv+body[9:13]
            e = Cipher(algorithms.AES(self.request.ltk[::-1]), modes.ECB()).encryptor()
            self.cipher = AESCCM(e.update(self.skd[::-1]), 4)
        elif body[0] == 5:
            self.rx = self.tx = 0
            self.queue.append((3, b'\x06'))
        elif body[0] in (6, 0xd):
            self.quiet = False
            self.later.append((self.encrypted, body[1] if body[0] == 0xd else 0))
            self.queue += self.held
            self.held.clear()
        elif body[0] == 2:
            self.later.append((self.gone, body[1]))

    # --- Bumble -------------------------------------------------------------------

    def run(self):                              # outside of the callbacks of the emulator
        while self.later:
            f, *a = self.later.popleft()
            f(*a)

    def add_controller(self, controller): self.controller = controller
    def remove_controller(self, controller): pass
    def on_address_changed(self, controller): pass

    def send_advertising_pdu(self, sender, packet):
        if isinstance(packet, ll.ConnectInd):
            self.wanted = bytes(packet.initiator_address)

    def advert(self, address, data):
        if self.controller:
            self.peer = hci.Address(address, hci.Address.RANDOM_DEVICE_ADDRESS)
            self.controller.on_ll_advertising_pdu(ll.AdvInd(self.peer, data))

    def send(self, kind, body):
        (self.held if self.quiet else self.queue).append((kind, body))

    def send_acl_data(self, sender, address, transport, pdu):
        for i in range(0, len(pdu), 27):
            self.send(1 if i else 2, pdu[i:i+27])

    def send_ll_control_pdu(self, sender_address, receiver_address, packet):
        if isinstance(packet, ll.EncReq):
            self.encrypt(packet)
        elif isinstance(packet, ll.TerminateInd):
            self.queue.append((3, bytes([2, packet.error_code])))
        elif isinstance(packet, ll.ConnectionUpdateInd):
            self.update(packet.interval, packet.latency, packet.timeout)
        else:
            raise AssertionError(packet)

    def data(self, first, body):
        if not self.controller:
            return
        self.up = body if first else self.up+body
        if len(self.up) >= 4 and len(self.up) >= 4+struct.unpack_from('<H', self.up)[0]:
            self.controller.on_link_acl_data(self.peer, 1, self.up)
            self.up = b''

    def encrypted(self, status):
        self.controller.on_le_encryption_change(self.controller.le_connections[self.peer], status)

    def gone(self, reason):
        if self.controller and self.peer in self.controller.le_connections:
            self.controller.on_le_disconnected(self.controller.le_connections[self.peer], reason)


class Desk:
    """The keyboard, its switches and the computers around it."""

    def __init__(self, machine):
        self.m, self.air, self.ms, self.was = machine, machine.peer, 0, False

    def get(self, name, size=1):
        return self.m.get(name, size)

    async def pump(self):
        while True:
            self.m.loop()
            self.ms = self.m.radio.now*5//16
            self.air.run()
            now = self.get('link')
            if self.was and not now and self.air.due is not None:
                self.air.reset()
            self.was = now
            await asyncio.sleep(0)

    async def ticks(self, ms):
        end = self.ms+ms
        while self.ms < end:
            await asyncio.sleep(0)

    async def tap(self, *keys, ms=60, after=90):
        self.m.down = set(keys)
        await self.ticks(ms)
        self.m.down = set()
        await self.ticks(after)

    async def slot(self, n, ms=60):
        """Fn and a digit."""
        self.m.down = {(5, 8)}
        await self.ticks(40)
        self.m.down = {(5, 8), (1, n)}
        await self.ticks(ms)
        self.m.down = set()
        await self.ticks(300)

    async def computer(self, name='Mac', address='F1:F2:F3:F4:F5:F6'):
        desk, central = self, Controller(name, link=self.air, public_address='21:22:23:24:25:26')
        dev = Device.with_hci(name, hci.Address(address), central, central)
        dev.irk, dev.central = os.urandom(16), central

        class Screen(PairingDelegate):
            async def display_number(self, number, digits=6):
                while desk.get('p') != PASSKEY:
                    await desk.ticks(5)
                await desk.ticks(30)
                for key in [(1, int(c) or 10) for c in f'{number:06d}']+[(5, 12)]:
                    await desk.tap(key, ms=20, after=20)
        dev.pairing_config_factory = lambda _: PairingConfig(
            sc=True, mitm=True, bonding=True, identity_address_type=hci.Address.RANDOM_DEVICE_ADDRESS,
            delegate=Screen(PairingDelegate.DISPLAY_OUTPUT_ONLY))
        await dev.power_on()
        return dev

    async def find(self, dev):
        self.air.controller = dev.central
        got = asyncio.get_running_loop().create_future()

        def seen(a):
            if not got.done() and 'Flow84' in str(a.data):
                got.set_result(a.address)
        dev.on('advertisement', seen)
        await dev.start_scanning(legacy=True)
        address = await asyncio.wait_for(got, 30)
        await dev.stop_scanning()
        dev.remove_listener('advertisement', seen)
        return address

    async def pair(self, dev):
        address = await self.find(dev)
        c = await dev.connect(address, timeout=20)
        peer = Peer(c)
        await peer.discover_services()
        chars = await peer.discover_characteristics()
        reports = [x for x in chars if x.uuid == UUID.from_16_bits(REPORT)]
        # Computers and telephones pair only when something is refused, and this is the first thing they try.
        try:
            await peer.subscribe(reports[0])
        except ATT_Error as e:
            assert e.error_code in (5, 15), e
        else:
            raise AssertionError('subscribed without a pairing: no computer would ever ask for one')
        await asyncio.wait_for(c.pair(), 30)
        assert c.encryption
        keys = []
        await peer.subscribe(reports[0], keys.append)
        await self.ticks(300)
        return SimpleNamespace(address=address, c=c, peer=peer, chars=chars, reports=reports, keys=keys)

    async def again(self, dev, known, private=False):
        """What a computer does by itself: finds the known address, connects, encrypts, waits for keys."""
        if private:
            a = hci.Address.generate_private_address(dev.irk)
            dev.random_address = dev.central.random_address = a
        assert str(await self.find(dev)) == str(known.address)
        kind = dict(own_address_type=hci.OwnAddressType.RANDOM) if private else {}
        c, keys = await dev.connect(known.address, timeout=20, **kind), []
        c.gatt_client.notification_subscribers[known.reports[0].handle] = {keys.append}
        await asyncio.wait_for(c.encrypt(), 20)
        for _ in range(100):
            await self.ticks(20)
            if self.get('ready'):
                break
        assert self.get('ready')
        await self.ticks(100)
        del keys[:]
        return SimpleNamespace(address=known.address, c=c, peer=Peer(c), reports=known.reports, keys=keys)


def play(machine, story):
    """Runs story(desk) while the keyboard works."""
    async def main():
        desk = Desk(machine)
        pump, demo = asyncio.create_task(desk.pump()), asyncio.create_task(story(desk))
        done, _ = await asyncio.wait([pump, demo], timeout=170, return_when=asyncio.FIRST_COMPLETED)
        for t in (pump, demo):
            t.cancel()
        await asyncio.gather(pump, demo, return_exceptions=True)
        assert done, f'stuck at {desk.ms} ms'
        for t in done:
            t.result()
    asyncio.run(main())
