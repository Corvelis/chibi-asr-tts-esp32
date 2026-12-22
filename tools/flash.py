"""Back up, preview, install or undo an echo build on a supported TTS layout."""
import argparse
import json
import os
from pathlib import Path
import sys
from images import ROOT, SIZE, APP, changes, check, digest, inputs, layout, project


def save(path, data):
    with path.open('xb') as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    check(path.read_bytes() == data, 'Backup readback failed')


def record(path, obj):
    save(path, (json.dumps(obj, indent=2)+'\n').encode())


def snapshot(folder, board, identity, raw):
    check(len(raw) == SIZE, 'Short flash read')
    folder.mkdir(mode=0o700, parents=True, exist_ok=False)
    save(folder/'flash.bin', raw)
    record(folder/'backup.json', dict(board=board, device=identity, original=digest(raw)))


def load(folder, board, identity=None):
    meta = json.loads((folder/'backup.json').read_text())
    check(meta['board'] == board and (identity is None or meta['device'] == identity),
          'Backup belongs to another device or board')
    raw = (folder/'flash.bin').read_bytes()
    check(digest(raw) == meta['original'], 'Damaged backup')
    layout(board, raw)
    return raw


def describe(board, raw, target):
    spans = changes(board, raw, target)
    for a, b in spans:
        print(f'  0x{a:06x} .. 0x{b-1:06x}  {b-a} bytes')
    print('Target SHA-256:', digest(target))
    return spans


def stage(folder, board, raw, target):
    layout(board, raw)
    layout(board, target)
    check(changes(board, raw, target), 'Already installed')
    save(folder/'target.bin', target)
    record(folder/'receipt.json', dict(board=board, original=digest(raw), target=digest(target)))


def undo(folder, board, raw, live, recover=False):
    layout(board, live)
    target = (folder/'target.bin').read_bytes()
    receipt = json.loads((folder/'receipt.json').read_text())
    check(receipt == dict(board=board, original=digest(raw), target=digest(target)),
          'Receipt does not match the images')
    restored = bytearray(live)
    for a, b in changes(board, raw, target):
        check(recover or live[a:b] == target[a:b] or live[a:b] == raw[a:b],
              'Updated area changed. Use --recover only after an interrupted write.')
        restored[a:b] = raw[a:b]
    return bytes(restored)


def transfer(api, esp, board, folder, identity, action, recover):
    live = api.read_flash(esp, 0, SIZE, no_progress=True)
    check(len(live) == SIZE, 'Short flash read')
    api.verify_flash(esp, [(0, live)])
    if action == 'backup':
        snapshot(folder, board, identity, live)
        print('Verified backup:', digest(live))
        return
    raw = load(folder, board, identity)
    if action == 'install':
        check(live == raw, 'Device changed since backup. Use a new backup directory.')
        target = project(board, raw, inputs(board))
        stage(folder, board, raw, target)
    else:
        target = undo(folder, board, raw, live, recover)
    spans = describe(board, live, target)
    if not spans:
        print('Already identical.')
        return
    api.verify_flash(esp, [(0, live)])
    for start, end in spans:
        for a in range(start, end, 1 << 20):
            b = min(a+(1 << 20), end)
            api.write_flash(esp, [(a, target[a:b])], compress=True, no_progress=True)
            api.verify_flash(esp, [(a, target[a:b])])
    api.verify_flash(esp, [(0, target)])
    print('Verified all 16 MiB.', flush=True)


def device(args, folder):
    import esptool
    board = args.board
    p4 = board == 'corep4x'
    with esptool.detect_chip(args.port, connect_attempts=3) as chip:
        check(chip.CHIP_NAME == ('ESP32-P4' if p4 else 'ESP32-S3') and
              not chip.secure_download_mode, 'Unexpected chip or secure download mode')
        check(not chip.get_secure_boot_enabled() and not chip.get_flash_encryption_enabled(),
              'Protected chip')
        if p4:
            check(300 <= chip.get_chip_revision() < 400, 'Requires P4 revision 3.x')
        mac = bytes(chip.read_mac())
        check(len(mac) == 6 and any(mac), 'Unknown device')
        esp = esptool.run_stub(chip)
        esptool.attach_flash(esp)
        check(esptool.detect_flash_size(esp) == '16MB', 'Expected 16 MiB')
        esp.flash_set_parameters(SIZE)
        transfer(esptool, esp, board, folder, digest(mac), args.action, args.recover)
        try:
            if p4:
                esp.hard_reset()
            else:
                esp.watchdog_reset()
        except OSError as exc:
            print(f'Verified. Reset not confirmed ({exc}). Check the device.', file=sys.stderr)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('action', choices=['backup', 'plan', 'install', 'restore'])
    p.add_argument('--board', required=True, choices=APP)
    p.add_argument('--port')
    p.add_argument('--backup', required=True, type=Path)
    p.add_argument('--yes', action='store_true', help='Allow writing the listed app and model areas')
    p.add_argument('--recover', action='store_true', help='Undo an interrupted write despite sector mismatch')
    args = p.parse_args()
    folder = args.backup.expanduser().resolve()
    check(not folder.is_relative_to(ROOT), 'Keep backups outside this source tree')
    check(not args.recover or args.action == 'restore', '--recover requires restore')
    if args.action == 'plan':
        raw = load(folder, args.board)
        describe(args.board, raw, project(args.board, raw, inputs(args.board)))
        return
    check(args.port, 'Specify the USB serial port')
    check(args.action == 'backup' or args.yes, 'Writing requires --yes')
    device(args, folder)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError) as exc:
        sys.exit(f'Stopped: {exc}')
