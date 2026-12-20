#!/usr/bin/env python3
"""The C++ converter (src/wav2studybox.cpp, used by File > Study Box recording converter in FlipNES.exe) must give the same tape as tools/wav2studybox.py.
Simulates a cassette recording (same generator as test_wav2studybox.py), converts it with both, and compares pages, sample offsets and the audio track;
also checks that the C++ FLAC encoder is lossless (decoded with ffmpeg).
    python3 tests/test_wav2sb.py            (builds /tmp/wav2sb with g++ if it is missing)"""
import os, struct, subprocess, sys, tempfile, shutil
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, '..'); sys.path[:0] = [HERE, os.path.join(ROOT, 'tools')]
src = open(os.path.join(HERE, 'test_wav2studybox.py')).read()
g = {'__file__': os.path.join(HERE, 'test_wav2studybox.py')}; exec(compile(src[:src.index('def parse(')], 't', 'exec'), g)      # just the recording simulator
BIN = '/tmp/wav2sb'
if not os.path.exists(BIN): subprocess.run(['g++', '-std=c++17', '-O2', os.path.join(HERE, 'wav2sb.cpp'), os.path.join(ROOT, 'src', 'wav2studybox.cpp'), '-o', BIN], check=True)
import wav2studybox as py
fails = 0
def check(ok, what):
    global fails; print(('PASS ' if ok else 'FAIL ') + what); fails += not ok
def parse(p):
    d = open(p, 'rb').read(); q = 12; pages = []; aud = None
    while q + 8 <= len(d):
        t, l = d[q:q + 4], struct.unpack_from('<I', d, q + 4)[0]; b = d[q + 8:q + 8 + l]; q += 8 + l
        if t == b'PAGE': pages.append((struct.unpack_from('<II', b, 0), b[8:]))
        else: aud = (struct.unpack_from('<I', b, 0)[0], b[4:])
    return pages, aud
tmp = tempfile.mkdtemp()
for name, env in (('normal recording', {}), ('rough recording (5% wobble, heavy hiss)', {'WOBBLE': '0.05', 'NOISE': '0.16'})):
    for k, v in env.items(): os.environ[k] = v
    g2 = {'__file__': g['__file__']}; exec(compile(src[:src.index('def parse(')], 't', 'exec'), g2)
    wav = os.path.join(tmp, 'a.wav'); g2['make_recording'](6, 14.0, wav)
    pyout, cppout = os.path.join(tmp, 'py.studybox'), os.path.join(tmp, 'cpp.studybox')
    py.main([wav, '-o', pyout]); subprocess.run([BIN, wav, cppout, '--wav'], capture_output=True, check=True)
    a, aa = parse(pyout); b, ba = parse(cppout)
    check(a == b and len(a) > 0, '%s: same %d page(s), offsets and bytes as the Python tool' % (name, len(a))); check(aa == ba, '%s: same WAV narration' % name)
    for k in env: del os.environ[k]
wav = os.path.join(tmp, 'a.wav'); g['make_recording'](6, 14.0, wav)
fl = os.path.join(tmp, 'f.studybox'); subprocess.run([BIN, wav, fl], capture_output=True, check=True); pf, af = parse(fl)
check(af and af[0] == 1 and af[1][:4] == b'fLaC', 'FLAC narration written (%.1f MB)' % (os.path.getsize(fl) / 1e6))
if shutil.which('ffmpeg') and af:
    open(os.path.join(tmp, 'a.flac'), 'wb').write(af[1]); r = subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(tmp, 'a.flac'), '-f', 's16le', os.path.join(tmp, 'a.raw')], capture_output=True)
    dec = np.fromfile(os.path.join(tmp, 'a.raw'), '<i2'); orig = np.frombuffer(open(wav, 'rb').read()[44:], '<i2').reshape(-1, 2)[:, 0]
    check(r.returncode == 0 and len(dec) == len(orig) and (dec == orig).all(), 'FLAC narration decodes (ffmpeg) to exactly the left channel')
noise = os.path.join(tmp, 'n.wav'); pcm = np.random.default_rng(1).normal(0, 3000, 44100 * 6).astype('<i2').tobytes()
open(noise, 'wb').write(b'RIFF' + struct.pack('<I', 36 + len(pcm)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 2, 44100, 176400, 4, 16) + b'data' + struct.pack('<I', len(pcm)) + pcm)
check(subprocess.run([BIN, noise, os.path.join(tmp, 'n.studybox')], capture_output=True).returncode != 0, 'noise only: refused ("no pages found")')
print('%d failure(s)' % fails); sys.exit(1 if fails else 0)
