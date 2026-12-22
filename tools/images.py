"""Build the 16 MiB update in memory. No serial access."""
from hashlib import sha256
import json
from pathlib import Path
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
SIZE = 16 << 20
SECTOR = 4096
APP = {'corep4x': 0x20000, 'cores3': 0x10000, 'stopwatch': 0x20000}
TABLE = {
    'corep4x': '0c0e43f23253a3a26cfcbce549d33fe27a79e2cdf62212176cae885b10ae664e',
    'cores3': 'db64440bd370f5455d4f8f5c2723f69e487b974f2ebfdac03386b653f4618e36',
    'stopwatch': '111cfaff57d4d03643d154be16376f7699378c3671bfd6bc86fc643196f7f9c1',
}
S3_BOOT = '2a71d69b471e20c2bac7fb469f3c6a807b3ebee780e348e5889db0da849ca363'
S3_OTA = 'f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0'
# Only these ranges can be changed. End addresses are exclusive.
ALLOWED = {
    'corep4x': [(0x20000, 0x820000), (0x830000, SIZE)],
    'cores3': [(0x10000, 0xfb0000)],
    'stopwatch': [(0x20000, 0x5f0000), (0x600000, 0x7e0000), (0x7f0000, 0xfb0000)],
}
P4_PARTS = [(0x520000, 0x300000), (0x830000, 0x200000),
            (0xe30000, 0x1d0000), (0x330000, 0x1f0000)]


def check(ok, message):
    if not ok:
        raise ValueError(message)


def digest(data):
    return sha256(data).hexdigest()


def layout(board, raw):
    check(len(raw) == SIZE, 'Expected 16 MiB flash')
    p4 = board == 'corep4x'
    table = 0x10000 if p4 else 0x8000
    check(digest(raw[table:table+0xc00]) == TABLE[board],
          'Unsupported partition layout. This installer does not repartition devices.')
    if p4:
        check(raw[0x2000] == 0xe9 and raw[0x200c:0x200e] == b'\x12\0', 'Unexpected P4 bootloader')
        boot = raw[0x2000:table]
        check(0 < boot[1] <= 16 and boot[23] == 1, 'Invalid boot header')
        pos = 24
        for _ in range(boot[1]):
            check(pos+8 <= len(boot), 'Invalid boot segment')
            pos += 8 + struct.unpack_from('<I', boot, pos+4)[0]
        pos = (pos+16) & ~15
        check(sha256(boot[:pos]).digest() == boot[pos:pos+32], 'Invalid boot checksum')
    else:
        check(digest(raw[:15104]) == S3_BOOT, 'Unexpected S3 bootloader')
        if board == 'cores3':
            check(digest(raw[0xe000:0x10000]) == S3_OTA, 'Unexpected CoreS3 OTA selection')


def check_range(board, a, b):
    check(0 <= a < b <= SIZE and a % SECTOR == b % SECTOR == 0 and
          any(x <= a and b <= y for x, y in ALLOWED[board]), 'Protected or unaligned sector')


def changes(board, before, after):
    check(len(before) == len(after) == SIZE, 'Invalid flash size')
    spans = []
    for pos in range(0, SIZE, SECTOR):
        end = pos + SECTOR
        if before[pos:end] == after[pos:end]:
            continue
        check_range(board, pos, end)
        if spans and spans[-1][1] == pos and pos not in (APP[board]+SECTOR, 0x330000):
            spans[-1][1] = end
        else:
            spans.append([pos, end])
    # Model sectors first, then the application, with the image header last.
    return sorted(spans, key=lambda x: (x[0] < 0x330000, -x[0]))


def inputs(board, root=ROOT):
    work = root/'work'
    manifest = json.loads((work/'manifest.json').read_text())
    def read(name):
        data = (work/name).read_bytes()
        check(data and digest(data) == manifest[name], 'Stale model file: '+name)
        return data

    p4 = board == 'corep4x'
    if p4:
        build = root/'boards/corep4x/build'
        app = (build/'chibi_corep4x.bin').read_bytes()
        table = (build/'partition_table/partition-table.bin').read_bytes()
    else:
        build = root/'boards/s3/.pio/build'/('watch' if board == 'stopwatch' else 'stack')
        app = (build/'firmware.bin').read_bytes()
        table = (build/'partitions.bin').read_bytes()
    check(digest(table) == TABLE[board], 'Wrong partition table in build')
    check(64 < len(app) <= 0x330000 - APP[board] and app[0] == 0xe9 and
          app[12:14] == (b'\x12\0' if p4 else b'\x09\0') and app[23] == 1 and
          sha256(app[:-32]).digest() == app[-32:], 'Invalid application image')
    check((b'ECHO 1.' if p4 else b'ECHO-S3 0.3.1') in app and b'CAPTION %s' in app,
          'Wrong firmware or build revision')
    for name in ['decoder.bin', 'stage.lzma', 'model.lzma' if p4 else 'tts.pack']:
        check(read(name) in app, 'Rebuild with matching '+name)
    chunks = [(APP[board], app)]
    if p4:
        asr, yomi, tail = read('echo_asr.bin'), read('echo_yomi.bin'), read('tail.bin')
        magic, flags, size, packed, crc = struct.unpack_from('<4s4I', asr)
        check((magic, flags, size, packed) == (b'CHB1', 1, 11181744, len(asr)-32)
              and zlib.crc32(zlib.decompress(asr[32:])) == crc, 'ASR container')
        check(yomi.endswith(tail) and tail in app and len(yomi) > 0x400000+len(tail)
              and zlib.crc32(zlib.decompress(yomi)) == 0x66b34478, 'Reading model')
        pos = (len(asr)+15) & ~15
        spill = yomi[0x400000:-len(tail)]
        check(0x6d0000 <= pos and pos+len(spill) <= 0x8c0000, 'Model overflow')
        expected = f'spillAddress={0x330000+pos-0x6d0000}, spillBytes={len(spill)};'
        check(expected.encode() in read('p4/echo_layout.h'), 'Inconsistent Yomi layout')
        data = asr.ljust(pos, b'\xff') + spill
        for a, n in P4_PARTS:
            chunks.append((a, data[:n]))
            data = data[n:]
        check(not data, 'P4 model too large')
        chunks.append((0xa30000, yomi[:0x400000]))
    else:
        marker = b'StopWatch' if board == 'stopwatch' else b'CoreS3'
        check(b'\x00'+marker+b'\x00' in app, 'Wrong S3 board')
        blob = read('trio.bin')
        check(len(blob) == 12937152 and zlib.crc32(blob) == 0x27e4194a, 'ASR/Yomi layout')
        pages = [p for p in range(0x33, 0xfb)
                 if board != 'stopwatch' or p not in (0x5f, 0x7e)]
        check((len(blob)+65535)//65536 <= len(pages), 'S3 model too large')
        for i in range(0, len(blob), 65536):
            chunks.append((pages[i//65536]*65536, blob[i:i+65536]))
    return chunks


def project(board, raw, chunks):
    layout(board, raw)
    target = bytearray(raw)
    end = 0
    for a, data in sorted(chunks):
        b = a+len(data)
        check(data and a >= end, 'Empty or overlapping image')
        check_range(board, a, (b+SECTOR-1)//SECTOR*SECTOR)
        target[a:b] = data
        end = b
    return bytes(target)
