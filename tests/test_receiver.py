"""The fourth slot: the USB receiver. The other side here is a model with its own encryption."""
import os
import struct
import unittest

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.ciphers.aead import AESCCM

import chip
from test_bluetooth import OUT, steps

KEY = bytes(range(1, 17))
ADVERTISING = 0x8e89bed6


def block(key, data): return Cipher(algorithms.AES(key), modes.ECB()).encryptor().update(data)


class Receiver:
    """Advertises every 10 ms, answers every packet of its connection after 150 us, says what it heard."""
    def __init__(self, key=KEY, lose=0):
        self.key, self.lose = key, lose
        a = bytearray(block(key, b'Flow84 receiver\0')[:6])
        a[5] |= 0xc0
        self.address, self.link, self.reports, self.ends, self.lights = bytes(a), None, [], [], None
        self.warm = self.next = self.connections = self.forged = self.count = self.events = 0
        self.nonces = set()
        self.fresh()

    def fresh(self):
        self.link, self.nonce = None, os.urandom(8)

    def heard(self, access, header, body, now):
        self.warm = now
        if self.link and now-self.link['last'] > 3200:
            self.ends.append('timeout')
            self.fresh()
        if access == ADVERTISING:
            if header & 15 == 5 and body[6:12] == self.address and not self.link:
                aa, crc, size, offset, interval, latency, timeout = struct.unpack('<I3sBHHHH', body[12:28])
                assert interval == 6 and body[33] & 31 in range(5, 17) and header & 0xffff == 0x22c5
                key = block(self.key[::-1], bytes(2)+body[:6][::-1]+self.nonce[::-1])
                assert (body[:6], self.nonce) not in self.nonces, 'the same key twice'
                self.nonces.add((body[:6], self.nonce))
                self.link = dict(aa=aa, hop=body[33] & 31, start=now+8, end=now+8+4*size, last=now, n=0, sn=0, nesn=0, got=0, sent=0,
                                 key=key, reply=None, first=True, flying=None)
                self.connections += 1
            return
        k = self.link
        if not k or access != k['aa']:
            return
        self.count += 1
        self.events += 1
        if self.lose and self.count % self.lose == 0:
            return
        began = now-1
        if k['first']:
            while began > k['end']:             # the first event was missed
                k['start'] += 24; k['end'] += 24
            assert k['start'] <= began, 'before the window'
            k['first'], k['anchor'] = False, began
        assert (began-k['anchor']) % 24 in (0, 1, 23), 'not at the time of an event'
        k['last'] = now
        h = header >> 16
        if (h >> 2 & 1) != k['sn']:
            k['sn'] ^= 1
            k['flying'] = None
        if (h >> 3 & 1) == k['nesn']:
            k['nesn'] ^= 1
            if h & 3 == 3:
                k['bye'] = body[1]
            elif body:
                assert struct.unpack('<HH', body[:4]) == (len(body)-4, 0x40)
                try:
                    plain = AESCCM(k['key'], tag_length=4).decrypt(struct.pack('<IB', k['got'], 0x80)+b'Flow84\0\0', body[4:], b'\2')
                except Exception:
                    self.forged += 1
                    self.ends.append('forged')
                    self.fresh()
                    return
                k['got'] += 1
                self.reports.append(plain)
        if k['flying'] is None:
            k['flying'] = b'\1', b''
            if self.lights is not None and k['got']:
                sealed = AESCCM(k['key'], tag_length=4).encrypt(struct.pack('<IB', k['sent'], 0)+b'Flow84\0\0', bytes([1, self.lights]), b'\2')
                k['sent'] += 1
                k['flying'], self.lights = (b'\2', struct.pack('<HH', len(sealed), 0x40)+sealed), None
        kind, data = k['flying']
        k['reply'] = kind[0] | k['nesn'] << 2 | k['sn'] << 3 | len(data) << 8, data

    def talk(self, access, crc, channel, frequency, now):
        k = self.link
        if access == ADVERTISING:
            if k or now < self.next or now-self.warm > 60 or frequency != {37: 2, 38: 26, 39: 80}[channel]:
                return None
            self.next = now+32
            return 0x1240, self.address+bytes([11, 255, 255, 255])+self.nonce
        if k and access == k['aa'] and k['reply']:
            reply, k['reply'] = k['reply'], None
            if 'bye' in k:
                self.ends.append(k['bye'])
                self.fresh()
            return reply


class Test(unittest.TestCase):
    def boot(self, peer, use=2):
        m = chip.boot(OUT, cable=True, lever='on')
        m.connect()
        answer = m.raw(7, 0, 0x4b, use, *KEY)
        self.assertEqual(bytes(answer[4:20]), bytes(16))        # the key is not told back
        m = chip.boot(OUT, store=m.store(), cable=False, lever='bt', peer=peer)
        steps(m, 3000)
        return m

    def hold(self, m, *keys, n=400):
        m.down = set(keys)
        steps(m, n)

    def test_typing_lights_idle_and_the_next_key(self):
        r = Receiver()
        m = self.boot(r)
        for key in ((3, 1), (3, 2)):
            self.hold(m, key); self.hold(m)
        keys = [p for p in r.reports if p[0] == 4]
        self.assertEqual([p[3] for p in keys], [4, 0, 22, 0])
        r.lights = 2
        self.hold(m, (3, 3)); self.hold(m)
        self.assertEqual(m.get('lights.1') if 'lights.1' in m.sym else m.get('leds'), 2)
        n = r.connections
        m.u.mem_write(m.sym['unused'], (595000).to_bytes(4, 'little'))      # ten minutes later
        steps(m, 12000)
        self.assertEqual((r.link, r.ends[-1]), (None, 0x13))
        del m.radio.dozes[:]
        steps(m, 4000)
        self.assertEqual(r.connections, n)
        self.assertTrue(m.radio.dozes)                          # everything off, the connection too
        del r.reports[:]
        self.hold(m, (3, 1), n=600)
        self.assertEqual((r.connections, r.reports[0][:4]), (n+1, b'\4\0\0\4'))

    def test_a_key_that_is_held_keeps_the_connection(self):
        r = Receiver()
        m = self.boot(r)
        self.hold(m, (3, 1), n=12000)
        self.assertEqual(r.ends, [])
        self.assertEqual([p[3] for p in r.reports if p[0] == 4], [4])

    def test_lost_packets(self):
        for lose in (2, 3, 5):
            r = Receiver(lose=lose)
            m = self.boot(r)
            del r.reports[:]
            for i in range(1, 8):
                self.hold(m, (3, i), n=120); self.hold(m, n=120)
            steps(m, 400)
            self.assertEqual([p[3] for p in r.reports if p[3]], [4, 22, 7, 9, 10, 11, 13], lose)

    def test_a_key_held_through_a_lost_connection_is_pressed_again(self):
        r = Receiver()
        m = self.boot(r)
        self.hold(m, (3, 1))
        r.fresh()                                               # the receiver was pulled out and plugged in
        del r.reports[:]
        steps(m, 3000)
        self.assertEqual(r.reports[0][3], 4)
        self.hold(m)
        self.assertEqual(r.reports[-1][3], 0)

    def test_another_key_and_no_key(self):
        r = Receiver(bytes(16))                                 # another receiver: not even called
        m = self.boot(r)
        self.hold(m, (3, 1))
        self.assertEqual((r.connections, r.reports), (0, []))
        r = Receiver(bytes(16)); r.address = Receiver().address # one that pretends
        m = self.boot(r)
        self.hold(m, (3, 1), n=2000)
        self.assertGreater(r.forged, 0)
        self.assertEqual(r.reports, [])
        r = Receiver()
        m = self.boot(r, use=0)                                 # taken away
        self.hold(m, (3, 1))
        self.assertEqual(r.connections, 0)


if __name__ == '__main__':
    unittest.main()
