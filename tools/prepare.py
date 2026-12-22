"""Download pinned inputs, then build all three offline voice layouts."""
from hashlib import sha256
from pathlib import Path
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

from ctc import build_model_bin
from layouts import layouts
from pack_model import compress
from phase import phase
from quantize import pack

ROOT = Path(__file__).resolve().parents[1]
INPUTS = json.loads((ROOT / 'tools/models.json').read_text())


def check_file(path, expected):
    h = sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    if h.hexdigest() != expected:
        raise ValueError(f'Unexpected SHA-256 for {path}. Check the input revision.')


def fetch(cache, name, offline):
    spec = INPUTS[name]
    path = cache / name
    if not path.exists():
        if offline:
            raise FileNotFoundError(f'Missing cached input: {name}')
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent) as folder:
            staged = Path(folder) / 'download'
            subprocess.run(['curl', '-q', '--proto', '=https', '--proto-redir', '=https',
                            '-fsSL', '--connect-timeout', '20', '--max-time', '600',
                            '--retry', '2', '-o', str(staged), spec['url']], check=True)
            check_file(staged, spec['sha256'])
            staged.replace(path)
    check_file(path, spec['sha256'])
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache', type=Path, default=ROOT / '.cache')
    parser.add_argument('--offline', action='store_true')
    args = parser.parse_args()
    if not __debug__ or sys.byteorder != 'little':
        parser.error('Use a little-endian host with Python assertions enabled.')
    cache = args.cache.resolve()
    os.chdir(ROOT)
    work = ROOT / 'work'
    work.mkdir(exist_ok=True)
    (work / 'manifest.json').unlink(missing_ok=True)
    files = {k: fetch(cache, k, args.offline) for k in INPUTS}
    print('Verified all inputs', flush=True)
    (work / 'asr').mkdir(exist_ok=True)
    for name in ['yomi.gguf', 'words.tsv', 'asr/model.safetensors', 'asr/config.json']:
        if files[name].resolve() != (work / name).resolve():
            shutil.copyfile(files[name], work / name)
    pack(files['voice/model.safetensors'].read_bytes(), work)
    compress(work)
    shutil.copyfile(files['voice/ailog-distill.bin'], work / 'decoder.bin')
    (work / 'phase.inc').write_text(phase(.85))
    (work / 'voice.h').write_text(
        '#pragma once\n#define CHIBI_VOICE "あいろぐ"\n#define CHIBI_PHASE 1\n'
        '#ifndef CHIBI_DISTILL\n#define CHIBI_DISTILL 1\n#endif\n')
    for script in ['pack_stage', 'pack_yomi']:
        subprocess.run([sys.executable, '-B', f'tools/{script}.py'], check=True)
    layouts(work)
    build_model_bin(work / 'asr', work / 'ctc.bin', 'q4_row', 9)
    subprocess.run([sys.executable, '-B', 'tools/pack_full.py'], check=True)
    for program in ['entropy', 'test_pack']:
        subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-O3', '-DCHECK_PACK',
                        '-Iboards/s3/include', f'tools/{program}.cpp', '-o', f'work/{program}'], check=True)
    subprocess.run([sys.executable, '-B', 'tools/pack_s3.py'], check=True)
    names = ['model.lzma', 'decoder.bin', 'stage.lzma', 'tts.pack', 'tail.bin',
             'echo_asr.bin', 'echo_yomi.bin', 'trio.bin', 'p4/echo_layout.h',
             'p4/asr_ranges.inc', 'asr_data.h', 'expanded_layout.h', 'phase.inc']
    hashes = {k: sha256((work/k).read_bytes()).hexdigest() for k in names}
    (work / 'manifest.json').write_text(json.dumps(hashes, indent=2)+'\n')
    print('Ready for CoreP4X, CoreS3 and StopWatch.')


if __name__ == '__main__':
    main()
