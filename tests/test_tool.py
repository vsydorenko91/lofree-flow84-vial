"""tools/bolt.py without a receiver."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path[:0] = [str(Path(__file__).resolve().parent.parent/'tools')]
import bolt

ADDRESS = bytes([0, 4, 42, 11, 45, 208])
DATA = bytes([1, 0, 0, 16, 1, 0x84, 0x46])+ADDRESS+bytes([1, 0, 1, 0])
NAME = bytes([1, 0, 1, 11])+b'Flow84 Vial'+bytes(2)


class Receiver:
    def __init__(self, *events, slots=None):
        self.notes, self.sent, self.rows, self.queue = [], [], slots or {}, events

    def discover(self, *a): return bytes(3)
    def events(self, seconds): return iter(self.queue)
    def slots(self): return dict(self.rows)
    def close(self): pass

    def ask(self, *a, **k):
        self.sent.append(a)
        if a[2] == 3:
            del self.rows[a[3]]
        return bytes(16)


class Tool(unittest.TestCase):
    def test_finds_only_this_keyboard(self):
        for a, b in (DATA, NAME), (NAME, DATA):
            bolt.discover(Receiver((0x4f, a), (0x4f, b)), ADDRESS)
        for at in 0, 4, 5, 7, 15:
            other = bytearray(DATA)
            other[at] ^= 1
            with self.assertRaises(RuntimeError):
                bolt.discover(Receiver((0x4f, bytes(other)), (0x4f, NAME)), ADDRESS)

    def test_pairing_ends_in_a_checked_slot(self):
        row = dict(name='Flow84 Vial', product='4684', kind=1, online=True)
        done = bytes([2, 0, 0, 0, 0, 0, 0, 0, 3])
        with patch.object(bolt, 'show', return_value=None), patch.object(bolt.time, 'sleep'):
            b = Receiver((0x54, bytes(9)), (0x4d, b'\0123456'), (0x54, done), slots={3: row})
            self.assertEqual(bolt.join(b, ADDRESS), 3)
            self.assertEqual(b.sent, [(0x82, 0xc1, 1, 0, *ADDRESS, 1, 20)])
            for events, cancelled in (((0x54, bytes([2, 2])),), False), ((), True):
                b = Receiver(*events)
                with self.assertRaises(RuntimeError):
                    bolt.join(b, ADDRESS)
                self.assertEqual(len(b.sent), 1+cancelled)

    def test_removes_only_a_disconnected_flow84(self):
        row = dict(name='Flow84 Vial', product='0002', kind=3, online=False)
        for change, allowed in ({}, True), (dict(online=True), False), (dict(name='MX Master 3S'), False):
            b = Receiver(slots={1: row | change})
            with patch.object(bolt, 'Bolt', lambda: b), patch.object(bolt.time, 'sleep'):
                if allowed:
                    bolt.clean(1)
                else:
                    with self.assertRaises(RuntimeError):
                        bolt.clean(1)
            self.assertEqual(b.sent, [(0x82, 0xc1, 3, 1)] if allowed else [])


if __name__ == '__main__':
    unittest.main()
