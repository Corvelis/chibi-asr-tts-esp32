"""Time ASR, reading and synthesis using 16 kHz mono PCM WAVs over USB."""
import argparse
import csv
import re
import sys
import time
import wave

SIGNATURE = {'corep4x': 'ECHO 1.4 ', 'cores3': 'ECHO-S3 0.3.1 CoreS3 ',
             'stopwatch': 'ECHO-S3 0.3.1 StopWatch '}


def wav_pcm(path):
    with wave.open(path, 'rb') as wav:
        n = wav.getnframes()
        if wav.getparams()[:3] != (1, 2, 16000) or not 4000 <= n <= 960000:
            raise ValueError('Use mono 16 kHz 16-bit PCM, 0.25 to 60 seconds')
        pcm = wav.readframes(n)
        if len(pcm) != 2*n:
            raise ValueError('Incomplete WAV')
        return pcm


def wait(port, prefix, seconds, probe=False):
    deadline = time.monotonic()+seconds
    next_probe = 0
    yomi = None
    while time.monotonic() < deadline:
        if probe and time.monotonic() >= next_probe:
            port.write(b'\n?\n')
            next_probe = time.monotonic()+2
        line = port.readline().decode(errors='replace').strip()
        if line.startswith(prefix):
            return line, yomi
        if line.startswith('YOMI ms='):
            yomi = int(line.split('=')[1].split()[0])
        if (line.startswith(('TIMEOUT', 'ERROR', 'FAIL', 'Guru Meditation')) or
                (probe and line.startswith('ECHO')) or
                (prefix == 'DONE ' and line.startswith('READY'))):
            raise RuntimeError('Wrong device, firmware error or no recognized speech')
    raise TimeoutError('Missing response: '+prefix)


def metrics(line, yomi):
    d = {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', line)}
    n = d.get('input', d.get('mic'))
    a, y, t, out = d['asr'], d.get('yomi', yomi), d['tts'], d['audio']
    if d['play'] or not n or y is None or not out:
        raise ValueError('Incomplete timing data')
    return n, a, y, t, out, round((a+y+t)/n, 4)


def measure(port, board, pcm, paced):
    p4 = board == 'corep4x'
    wait(port, SIGNATURE[board], 25, probe=True)
    mode = (' 7' if paced else ' 0') if p4 else ''
    time.sleep(.3)
    port.write(f'PCM {len(pcm)//2} 0{mode}\n'.encode())
    if p4:
        wait(port, 'SEND', 6)
    else:
        # USB CDC can truncate the short SEND line on S3.
        time.sleep(.32)
    size = 2048 if p4 else 256
    for i in range(0, len(pcm), size):
        chunk = pcm[i:i+size]
        if port.write(chunk) != len(chunk):
            raise IOError('Incomplete USB transfer')
        if not p4:
            time.sleep(.004)
    values = metrics(*wait(port, 'DONE ', 60+len(pcm)//4000))
    if abs(values[0]-len(pcm)//32) > 1:
        raise ValueError('Input duration mismatch')
    return values


def main():
    import serial
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--board', required=True, choices=SIGNATURE)
    p.add_argument('--port', required=True)
    p.add_argument('--paced', action='store_true', help='CoreP4X only: simulate live capture')
    p.add_argument('wav', nargs='+')
    args = p.parse_args()
    if args.paced and args.board != 'corep4x':
        p.error('--paced requires corep4x')
    out = csv.writer(sys.stdout)
    out.writerow('case board mode input_ms asr_ms yomi_ms tts_ms audio_ms total_rtf'.split())
    port = serial.Serial(None, 115200, timeout=.5, write_timeout=6)
    port.dtr = port.rts = False
    port.port = args.port
    with port:
        for i, path in enumerate(args.wav, 1):
            values = measure(port, args.board, wav_pcm(path), args.paced)
            out.writerow((i, args.board, 'paced' if args.paced else 'batch', *values))
            sys.stdout.flush()


if __name__ == '__main__':
    main()
