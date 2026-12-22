"""Checks that require no serial connection, model files or device backups."""
import csv
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import bench
import images


class SerialStub:
    def __init__(self, *lines):
        self.lines = iter(lines)
        self.sent = []

    def write(self, payload):
        self.sent.append(payload)
        return len(payload)

    def readline(self):
        return next(self.lines).encode()


class TestTools(unittest.TestCase):
    def test_bench(self):
        with (ROOT/'docs/benchmark.csv').open() as f, patch.object(bench.time, 'sleep'):
            for row in csv.DictReader(f):
                board = row['board']
                paced = row['mode'] == 'paced'
                y = row['yomi_ms']
                key = 'mic' if paced else 'input'
                tail = '' if paced else ' parts=4 yomi='+y
                done = f'DONE {key}=10000 asr={row["asr_ms"]} tts={row["tts_ms"]} audio={row["audio_ms"]} play=0{tail}'
                port = SerialStub(bench.SIGNATURE[board]+'heap=100', 'SEND' if paced else 'SEN',
                                  'YOMI ms='+y, done)
                pcm = bytes(320000)
                result = bench.measure(port, board, pcm, paced)
                self.assertEqual(result[-1], float(row['total_rtf']))
                self.assertEqual(port.sent[1], b'PCM 160000 0 7\n' if paced else b'PCM 160000 0\n')
                self.assertEqual(b''.join(port.sent[2:]), pcm)

    def test_other_device(self):
        port = SerialStub('ECHO-S3 0.3.1 StopWatch heap=100')
        with self.assertRaises(RuntimeError):
            bench.measure(port, 'cores3', bytes(8000), False)
        self.assertEqual(port.sent, [b'\n?\n'])

    def test_write_order(self):
        raw = bytes(images.SIZE)
        for board, app in images.APP.items():
            data = bytearray(raw)
            for addr in [app, app+4096, 0x330000]:
                data[addr] = 1
            self.assertEqual([a for a, b in images.changes(board, raw, data)],
                             [0x330000, app+4096, app])
            data[0] = 1
            with self.assertRaises(ValueError):
                images.changes(board, raw, data)
            with self.assertRaises(ValueError):
                images.layout(board, raw)


if __name__ == '__main__':
    unittest.main()
