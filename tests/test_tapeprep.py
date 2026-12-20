#!/usr/bin/env python3
"""The WAV preparation inside FlipNES (src/tapeprep.cpp, File > Study Box recording converter > Prepare a .wav for the converter) must give files
that the converter reads as the same pages as the original recording, and must turn a plain sound into a tape the converter reads.
    python3 tests/test_tapeprep.py          (builds /tmp/tapeprep and /tmp/wav2sb with g++ when missing)"""
import os, struct, subprocess, sys, tempfile, shutil
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, '..'); sys.path[:0] = [HERE, os.path.join(ROOT, 'tools')]
src = open(os.path.join(HERE, 'test_wav2studybox.py')).read(); g = {'__file__': os.path.join(HERE, 'test_wav2studybox.py')}; exec(compile(src[:src.index('def parse(')], 't', 'exec'), g)
def build(out, *files):
    if not os.path.exists(out): subprocess.run(['g++', '-std=c++17', '-O2', '-o', out] + [os.path.join(ROOT, f) for f in files], check=True)
build('/tmp/tapeprep', 'tests/tapeprep.cpp', 'src/tapeprep.cpp', 'src/wav2studybox.cpp'); build('/tmp/wav2sb', 'tests/wav2sb.cpp', 'src/wav2studybox.cpp')
import mkstudybox as mk
fails = 0
def check(ok, what):
    global fails; print(('PASS ' if ok else 'FAIL ') + what); fails += not ok
def pages(p):
    d = open(p, 'rb').read(); q = 12; out = []
    while q + 8 <= len(d):
        t, l = d[q:q + 4], struct.unpack_from('<I', d, q + 4)[0]
        if t == b'PAGE': out.append(d[q + 16:q + 8 + l])
        q += 8 + l
    return out
def wav(path, arr, rate, ch):
    raw = np.asarray(arr, '<i2').tobytes(); open(path, 'wb').write(b'RIFF' + struct.pack('<I', 36 + len(raw)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, ch, rate, rate * 2 * ch, 2 * ch, 16) + b'data' + struct.pack('<I', len(raw)) + raw)
def run(*a): return subprocess.run(list(a), capture_output=True, text=True)
tmp = tempfile.mkdtemp(); T = lambda n: os.path.join(tmp, n)
rec = T('rec.wav'); g['make_recording'](6, 14.0, rec); d = open(rec, 'rb').read(); st = np.frombuffer(d[44:], '<i2').reshape(-1, 2)
run('/tmp/wav2sb', rec, T('ref.studybox')); ref = pages(T('ref.studybox')); check(len(ref) > 0, 'reference recording converts (%d pages)' % len(ref))
def via(name, path, *opts):
    r = run('/tmp/tapeprep', path, T(name + '.wav'), *opts); c = run('/tmp/wav2sb', T(name + '.wav'), T(name + '.studybox')); return r, (pages(T(name + '.studybox')) if c.returncode == 0 else None)
r, p = via('auto', rec); check(p == ref and 'Fix a recording' in r.stdout, 'automatic mode fixes a good recording: same pages after conversion')
wav(T('swap.wav'), st[:, ::-1], 44100, 2); r, p = via('swap', T('swap.wav')); check(p == ref and 'moved to the right' in r.stdout, 'swapped channels are put right')
wav(T('mono.wav'), st[:, 1], 44100, 1); r, p = via('mono', T('mono.wav')); check(p == ref, 'mono recording (data only) becomes stereo with the data on the right')
if shutil.which('ffmpeg'):
    for sr in (22050, 48000):
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', rec, '-ar', str(sr), T('r.wav')], check=True); r, p = via('r%d' % sr, T('r.wav')); check(p == ref, '%d Hz recording gives the same pages' % sr)
t = np.arange(int(0.6 * 22050)) / 22050.0; wav(T('snd.wav'), 12000 * np.sin(2 * np.pi * 660 * t) * np.exp(-4 * t), 22050, 1)
r, p = via('make', T('snd.wav')); exp = [mk.page_bytes(i) + bytes(40) for i in range(6)]
check(p is not None and len(p) == 6 and all(a[:24] == mk.page_bytes(i) for i, a in enumerate(p)), 'a plain sound becomes a tape with 6 self-test pages the converter reads')
out = np.frombuffer(open(T('make.wav'), 'rb').read()[44:], '<i2').reshape(-1, 2); check(abs(out[:, 0]).max() > 5000 and out.shape[0] > 44100 * 5, 'the sound is on the left channel of the result')
os.makedirs(T('pf')); rng = np.random.default_rng(5); files = [bytes(rng.integers(1, 256, n, dtype=np.uint8)) for n in (300, 50, 1200)]
for i, b in enumerate(files): open(T('pf/p%d.bin' % (i + 1)), 'wb').write(b)
r, p = via('own', T('snd.wav'), '--once', '--gap', '0.5', *sum([['--page-file', T('pf/p%d.bin' % (i + 1))] for i in range(3)], [])); check(p == files, 'own page files: pages come back byte for byte')
r = run('/tmp/tapeprep', T('snd.wav'), T('x.wav'), '--mode', 'fix'); check('CHECK FAILED' in r.stdout, 'forcing "fix" on a plain sound reports that it will not convert')
open(T('junk.wav'), 'wb').write(b'junk'); check(run('/tmp/tapeprep', T('junk.wav'), T('j.wav')).returncode != 0, 'a file that is not a WAV is refused')
print('%d failure(s)' % fails); sys.exit(1 if fails else 0)
