#!/usr/bin/env python3
"""Round trip for tools/wav2studybox.py: simulate a cassette recording of known pages (MFM on the right channel, impaired like a real tape),
convert it, compare, then run the converted tape through the emulator with the synthetic BIOS.
    python3 tests/test_wav2studybox.py [sbtest_binary]      (default /tmp/sbtest, built from tests/studybox.cpp)"""
import os, struct, subprocess, sys, tempfile, numpy as np
from scipy.signal import butter, sosfilt
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
import wav2studybox as w2s, mkstudybox as mk

RATE = 44100; BIT = RATE / 4800.0; LEAD = 3000; OS = 8
rng = np.random.default_rng(7)

def page_payload(p):
    tail = bytes(rng.integers(1, 256, 100, dtype=np.uint8))          # random, never 0, so the last byte is non-zero
    return mk.page_bytes(p) + bytes(40) + tail                         # 40 zero bytes inside the page = padding that must NOT split it

def mfm_bits(payload):
    b = [0] * LEAD + [1]
    for v in payload: b += [0] + [(v >> (7 - i)) & 1 for i in range(8)]
    return b

def transitions(bits, t0):
    """times (s) of MFM transitions: clock at the start of a cell when prev and cur bits are 0, data in the middle of a 1 cell"""
    out = []; prev = 0
    for m, b in enumerate(bits):
        if prev == 0 and b == 0: out.append(t0 + m / 4800.0)
        if b: out.append(t0 + (m + 0.5) / 4800.0)
        prev = b
    return out

WOBBLE = float(os.environ.get('WOBBLE', 0.015)); NOISE = float(os.environ.get('NOISE', 0.02))   # env overrides for stress runs
def warp(t): return t + (WOBBLE / (2 * np.pi * 0.5)) * np.sin(2 * np.pi * 0.5 * t)     # tape speed wobble (default +-1.5 %)

def make_recording(npages, seconds, path):
    spans, trans, truth = [], [], []
    t = 1.0                                                              # first page starts 1 s into the tape
    for p in range(npages):
        pay = page_payload(p); bits = mfm_bits(pay); tr = transitions(bits, t)
        # tone starts at the first clock transition (cell 0), data region starts when the terminator cell ends
        truth.append((p, pay, warp(tr[0]) * RATE, warp(t + (LEAD + 1) / 4800.0) * RATE))
        trans += tr; end = t + len(bits) / 4800.0; spans.append((t - 0.01, end + 0.01))
        t = end + (0.0 if p == 3 else 0.25)                              # page 4 follows page 3 with no gap at all
    tt = warp(np.array(trans)); n = int(seconds * RATE)
    ts = tt * RATE * OS; grid = np.arange(n * OS)
    level = (np.searchsorted(ts, grid) % 2) * 2.0 - 1.0
    gate = np.zeros(n * OS)
    for a, b in spans: gate[int(warp(a) * RATE * OS):int(warp(b) * RATE * OS)] = 1.0
    sq = level * gate * 0.5
    sos = butter(2, 7000, fs=RATE * OS, output='sos'); sig = sosfilt(sos, sq)[::OS]       # limited head bandwidth
    tsec = np.arange(n) / RATE
    sig = sig * (1 + 0.2 * np.sin(2 * np.pi * 0.3 * tsec)) + 0.03 + rng.normal(0, NOISE, n)   # level drift, DC offset, hiss
    left = 0.3 * np.sin(2 * np.pi * 440 * tsec)
    st = np.stack([np.clip(left * 32767, -32768, 32767), np.clip(sig * 32767, -32768, 32767)], 1).astype('<i2')
    pcm = st.tobytes()
    open(path, 'wb').write(b'RIFF' + struct.pack('<I', 36 + len(pcm)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 2, RATE, RATE * 4, 4, 16) + b'data' + struct.pack('<I', len(pcm)) + pcm)
    return truth

def parse(path):
    d = open(path, 'rb').read(); p = 12; pages = []; aud = None
    while p + 8 <= len(d):
        ln = struct.unpack_from('<I', d, p + 4)[0]; b = d[p + 8:p + 8 + ln]
        if d[p:p + 4] == b'PAGE': pages.append((struct.unpack_from('<II', b)[0], struct.unpack_from('<II', b)[1], bytes(b[8:])))
        elif d[p:p + 4] == b'AUDI': aud = (struct.unpack_from('<I', b)[0], b[4:])
        p += 8 + ln
    return pages, aud

fails = 0
def check(ok, what):
    global fails; print(('PASS ' if ok else 'FAIL ') + what); fails += (not ok)

tmp = tempfile.mkdtemp(); wavp = os.path.join(tmp, 'tape.wav'); NP = 6
truth = make_recording(NP, 14.0, wavp)
out = os.path.join(tmp, 'selftest.studybox')
rc = w2s.main([wavp, '-o', out]); check(rc == 0 and os.path.exists(out), 'converter runs')
pages, aud = parse(out)
check(len(pages) == NP, 'finds all %d pages (found %d)' % (NP, len(pages)))
ok = len(pages) == NP
for (lead, data, by), (p, pay, tl, td) in zip(pages, truth):
    if by != pay: ok = False; print('   page %d bytes differ: got %d bytes, expected %d; first diff at %s' % (p, len(by), len(pay), next((i for i in range(min(len(by), len(pay))) if by[i] != pay[i]), None)))
check(ok, 'every page decodes to exactly the recorded bytes (incl. 40 zero padding bytes inside, none lost at the end)')
if len(pages) == NP:
    dl = max(abs(l - t[2]) for (l, d, b), t in zip(pages, truth)); dd = max(abs(d - t[3]) for (l, d, b), t in zip(pages, truth))
    print('   largest offset error: lead-in %.2f samples, data %.2f samples' % (dl, dd))
    # the first edge of a tone that starts out of silence has no zero crossing, so the lead-in start can be up to one bit cell (9.2 samples) late
    check(dl < BIT and dd < 3, 'lead-in offset within one bit cell, data offset within 3 samples (68 us)')
check(aud is not None and aud[0] == 0, 'audio chunk present (WAV)')
if aud:
    n = (len(aud[1]) - 44) // 2; check(abs(n - 14 * RATE) < 2, 'narration is the full length at the original rate')
    a = np.frombuffer(aud[1][44:], '<i2').astype(float); t = np.arange(len(a)) / RATE
    check(abs(np.sqrt(np.mean(a ** 2)) / 32767 - 0.3 / np.sqrt(2)) < 0.01 and np.corrcoef(a[:44100], np.sin(2 * np.pi * 440 * t[:44100]))[0, 1] > 0.99, 'narration is the LEFT channel, untouched')
# channel auto-detection: swap the channels
sw = os.path.join(tmp, 'swapped.wav'); d = bytearray(open(wavp, 'rb').read()); a = np.frombuffer(bytes(d[44:]), '<i2').reshape(-1, 2)[:, ::-1].copy(); d[44:] = a.tobytes(); open(sw, 'wb').write(bytes(d))
rc = w2s.main([sw, '-o', os.path.join(tmp, 'sw.studybox'), '--report']); p2, _ = parse(out); check(rc == 0, 'channels swapped: data channel found automatically')
# nothing but noise -> clean refusal
nz = os.path.join(tmp, 'noise.wav'); pcm = (rng.normal(0, 3000, RATE * 3 * 2)).astype('<i2').tobytes()
open(nz, 'wb').write(b'RIFF' + struct.pack('<I', 36 + len(pcm)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 2, RATE, RATE * 4, 4, 16) + b'data' + struct.pack('<I', len(pcm)) + pcm)
try: w2s.main([nz, '--report']); check(False, 'noise is rejected')
except SystemExit as e: check('No pages found' in str(e), 'noise only: reports "no pages found" instead of inventing data')
# FLAC option
import shutil
if shutil.which('ffmpeg'):
    fl = os.path.join(tmp, 'flac.studybox'); w2s.main([wavp, '-o', fl, '--flac']); pf, af = parse(fl)
    check(af is not None and af[0] == 1 and af[1][:4] == b'fLaC' and [x[2] for x in pf] == [x[2] for x in pages], '--flac stores a FLAC narration with identical pages (%.1f MB vs %.1f MB)' % (os.path.getsize(fl) / 1e6, os.path.getsize(out) / 1e6))
# emulator: run the converted tape through the synthetic BIOS
sbt = sys.argv[1] if len(sys.argv) > 1 else '/tmp/sbtest'
if os.path.exists(sbt):
    open(os.path.join(tmp, 'selftest_bios.bin'), 'wb').write(mk.build_bios()); open(os.path.join(tmp, 'expected.txt'), 'w').write(mk.expected().hex())
    r = subprocess.run([sbt, tmp], capture_output=True, text=True); txt = r.stdout
    key = ['BIOS ran to the end', 'BIOS self-check passed', 'bytes read through $4200 equal', 'tape audio is mixed in', 'tape audio is silent']
    for k in key:
        line = next((l for l in txt.splitlines() if k in l), ''); check(line.startswith('PASS'), 'emulator + converted tape: ' + k)
else: print('SKIP emulator run (no %s)' % sbt)
print('%d failure(s)' % fails); sys.exit(1 if fails else 0)
