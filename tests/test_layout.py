"""Offline integration test. Device images stay local and are never modified."""
import argparse
import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import flash
import images


class Device:
    def __init__(self, data):
        self.data = bytearray(data)
        self.writes = []

    def read_flash(self, esp, start, length, **kwargs):
        return bytes(self.data[start:start+length])

    def verify_flash(self, esp, ranges):
        for a, data in ranges:
            images.check(self.data[a:a+len(data)] == data, 'Verify failed')

    def write_flash(self, esp, ranges, **kwargs):
        for a, data in ranges:
            images.check(a % images.SECTOR == len(data) % images.SECTOR == 0, 'Alignment')
            self.writes.append(a)
            self.data[a:a+len(data)] = data


args = None


@unittest.skipIf(args is None and __name__ != "__main__", "Pass a local flash image on the command line")
class Layout(unittest.TestCase):
    def test_roundtrip(self):
        board = args.board
        raw = args.image.read_bytes()
        chunks = images.inputs(board)
        target = images.project(board, raw, chunks)
        if args.reference:
            reference = args.reference.read_bytes()
            for a, data in chunks[1:]:
                self.assertTrue(reference[a:a+len(data)] == data, hex(a))
        for other in images.APP:
            if other != board:
                with self.assertRaises(ValueError):
                    images.layout(other, raw)
        with self.assertRaises(ValueError):
            images.layout(board, raw[:-1])
        damaged = bytearray(raw)
        damaged[0x10000 if board == 'corep4x' else 0x8000] ^= 1
        with self.assertRaises(ValueError):
            images.layout(board, damaged)
        blocked = dict(corep4x=[0, 0x820000], cores3=[0, 0xff0000],
                       stopwatch=[0, 0x5f0000, 0x7e0000])
        for a in blocked[board]:
            with self.assertRaises(ValueError):
                images.project(board, raw, [(a, b'!')])
        with self.assertRaises(ValueError):
            images.project(board, raw, [chunks[0], chunks[0]])
        dev = Device(raw)
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
            folder = Path(tmp)/'backup'
            def run(action, key='device', recover=False):
                flash.transfer(dev, None, board, folder, key, action, recover)
            run('backup')
            with self.assertRaises(FileExistsError):
                run('backup')
            with self.assertRaises(ValueError):
                run('install', 'wrong')
            dev.data[0] ^= 1
            with self.assertRaises(ValueError):
                run('install')
            dev.data[0] ^= 1
            self.assertFalse(dev.writes)
            with patch.object(flash, 'inputs', return_value=chunks):
                run('install')
            self.assertTrue(dev.data == target)
            if raw[images.APP[board]:images.APP[board]+4096] != target[images.APP[board]:images.APP[board]+4096]:
                self.assertEqual(dev.writes[-1], images.APP[board])
            nvs = 0x11000 if board == 'corep4x' else 0x9000
            dev.data[nvs] ^= 1
            run('restore')
            dev.data[nvs] ^= 1
            self.assertTrue(dev.data == raw)
            dev.data[:] = target
            dev.data[dev.writes[0]] ^= 1
            with self.assertRaises(ValueError):
                run('restore')
            run('restore', recover=True)
            self.assertTrue(dev.data == raw)
            (folder/'flash.bin').write_bytes(b'bad')
            with self.assertRaises(ValueError):
                run('restore')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--board', required=True, choices=images.APP)
    parser.add_argument('--image', required=True, type=Path, help='Supported pre-install 16 MiB dump')
    parser.add_argument('--reference', type=Path, help='Optional known-good echo dump')
    args = parser.parse_args()
    unittest.main(argv=[sys.argv[0]])
