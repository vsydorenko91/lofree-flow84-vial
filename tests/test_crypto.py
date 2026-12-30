"""crypto.c on this computer: samples of the specifications, then the cryptography package."""
from collections import Counter
import ctypes
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from cryptography.hazmat.primitives.ciphers import algorithms
from cryptography.hazmat.primitives.ciphers.aead import AESCCM
from cryptography.hazmat.primitives.cmac import CMAC

ROOT = Path(__file__).resolve().parents[1]
NOISE = '''int noise_mode; static unsigned long long x=1;
int power_noise(void) {
    if (noise_mode) return noise_mode==2 ? -1 : 912;
    x=x*6364136223846793005ull+1442695040888963407ull;
    return 912+(x>>40&1);
}
'''


class Crypto(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        t = tempfile.TemporaryDirectory()
        cls.addClassCleanup(t.cleanup)
        folder, aes = Path(t.name), ROOT/'local/tiny-aes'
        (folder/'noise.c').write_text(NOISE)
        subprocess.run([sys.executable, '-m', 'ziglang', 'cc', '-shared', '-fPIC', '-O1', '-w', '-DCBC=0', '-DCTR=0',
                        '-DECB=1', f'-I{aes}', '-o', folder/'c.so', ROOT/'src/crypto.c', aes/'aes.c', folder/'noise.c'],
                       check=True)
        cls.c, cls.s = ctypes.CDLL(str(folder/'c.so')), ctypes.create_string_buffer(184)

    def seal(self, n, central, first, data):
        b = ctypes.create_string_buffer(data, 40)
        self.c.cipher_seal(self.s, n, central, first, b, len(data))
        return b.raw[:len(data)+4]

    def open(self, n, central, first, data):
        b = ctypes.create_string_buffer(data, 40)
        ok = self.c.cipher_open(self.s, n, central, first, b, len(data)-4) & 1
        return b.raw[:len(data)-4] if ok else None

    def test_sample_of_the_core_specification(self):            # volume 6, part C, 1.1
        little = lambda x, n: x.to_bytes(n, 'little')
        self.c.cipher_start(self.s, bytes.fromhex('4C68384139F574D836BCF34E9DFB01BF')[::-1],
                            little(0xACBDCEDFE0F10213, 8)+little(0x0213243546576879, 8),
                            little(0xBADCAB24, 4)+little(0xDEAFBABE, 4))
        self.assertEqual(self.s.raw[:16].hex(), '99ad1b5226a37e3e058e3b8e27c2c666')
        self.assertEqual(self.seal(0, True, 3, b'\x06').hex(), '9fcda7f448')
        self.assertEqual(self.seal(0, False, 3, b'\x06').hex(), 'a34c13a415')

    def test_random_packets(self):
        for i in range(500):
            iv = os.urandom(8)
            self.c.cipher_start(self.s, os.urandom(16), os.urandom(16), iv)
            n, d, central, first = int.from_bytes(os.urandom(4), 'little'), os.urandom(1+i % 27), i & 1, 1+i % 3
            want = AESCCM(self.s.raw[:16], 4).encrypt((n | central << 39).to_bytes(5, 'little')+iv, d, bytes([first]))
            self.assertEqual((self.seal(n, central, first, d), self.open(n, central, first, want)), (want, d))
            broken = bytearray(want)
            broken[i % len(want)] ^= 1 << i % 8
            for bad in ((n, central, first, bytes(broken)), (n+1 & 0xffffffff, central, first, want),
                        (n, central, first ^ 2, want)):
                self.assertIsNone(self.open(*bad))

    def test_cmac(self):
        out = ctypes.create_string_buffer(16)
        for size in list(range(1, 81))*3:
            key, data = os.urandom(16), os.urandom(size)
            c = CMAC(algorithms.AES(key))
            c.update(data)
            self.c.cmac(key, data, size, out)
            self.assertEqual(out.raw, c.finalize())

    def test_random_numbers(self):
        mode = ctypes.c_int.in_dll(self.c, 'noise_mode')
        for bad in (1, 2):                      # a stuck or a dead source never gets ready
            mode.value = bad
            self.assertFalse(any(self.c.random_ready() & 1 for _ in range(3000)))
        mode.value = 0
        while not self.c.random_ready() & 1:
            pass
        out, seen, bits = ctypes.create_string_buffer(8), set(), Counter()
        for _ in range(4000):
            self.c.random_bytes(out, 8)
            seen.add(out.raw)
            bits.update(j for j in range(64) if out.raw[j//8] >> j % 8 & 1)
        self.assertEqual(len(seen), 4000)
        self.assertTrue(all(1800 < bits[j] < 2200 for j in range(64)))


if __name__ == '__main__':
    unittest.main()
