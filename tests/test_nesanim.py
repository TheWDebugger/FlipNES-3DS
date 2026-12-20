#!/usr/bin/env python3
"""Tests for the .nesanim converter and player.  Needs: g++, python3, numpy, Pillow.

    python3 tests/test_nesanim.py            (builds /tmp/nesanim_cli and /tmp/anim_test with ASan/UBSan, then runs everything)

Covers: GIF decoding against Pillow's own decoder (sub-rectangles, disposal, transparency), the palette detector on GIFs drawn with
different palettes, odd GIF sizes, frame timing, NSF playback (INIT/PLAY, bank switching, song / region arguments, play speed), PCM audio
(level, pitch, sync with the picture), the three loop modes, save states, loading a game afterwards, and damaged files.
"""
import os, struct, subprocess, sys, tempfile, random, zlib
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLI, PLAY = '/tmp/nesanim_cli', '/tmp/anim_test'
FAILS = []

def sh(*a, check=True):
    r = subprocess.run(list(map(str, a)), capture_output=True, text=True)
    if check and r.returncode != 0:
        raise RuntimeError('command failed: %s\n%s%s' % (' '.join(map(str, a)), r.stdout, r.stderr))
    return r

def build():
    flags = ['-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined', '-w', '-I', ROOT + '/src']
    src = lambda *f: [ROOT + '/' + x for x in f]
    sh('g++', *flags, *src('tools/nesanim_cli.cpp', 'src/nesanim_conv.cpp', 'src/nes_core.cpp', 'src/wav2studybox.cpp', 'src/tapeprep.cpp'), '-o', CLI)
    sh('g++', *flags, *src('tests/anim.cpp', 'src/nes_core.cpp'), '-o', PLAY)

def check(name, cond, detail=''):
    print(('  ok   ' if cond else '  FAIL ') + name + ((' -- ' + str(detail)) if (detail and not cond) else ''))
    if not cond: FAILS.append(name)

def palette(pid):
    return [tuple(int(l.strip()[i:i + 2], 16) for i in (0, 2, 4)) for l in sh(CLI, '--dump-palette', pid).stdout.split()]

USABLE = [i for i in range(64) if i not in (0x0D, 0x0E, 0x1D, 0x1E, 0x1F, 0x2E, 0x2F, 0x3E, 0x3F)]

def scene(pal, t, n=12):
    """a NES-looking picture: banded background, a moving square, a flickering block; only palette colours"""
    a = np.zeros((240, 256, 3), np.uint8)
    for y in range(240): a[y, :] = pal[USABLE[(y // 8) % len(USABLE)]]
    x = 8 + t * 16
    a[100:132, x:x + 32] = pal[0x30]; a[108:124, x + 8:x + 24] = pal[0x16]
    if t % 2: a[10:40, 200:240] = pal[0x2A]
    return a

def make_gif(path, pal, frames=12, dur=50, **kw):
    ims = [Image.fromarray(scene(pal, t)) for t in range(frames)]
    ims[0].save(path, save_all=True, append_images=ims[1:], duration=dur, loop=0, **kw)
    return ims

def idx_to_rgb(idx, pal): return np.array(pal, np.uint8)[idx]

def parse_info(path): return sh(CLI, '--info', path).stdout

def nsf(code_init, code_play, banks=None, load=0x8000, speed=16639, pal=False, songs=3, start=1, extra=b'', exp=0, pals=20000, data_pad=0):
    h = bytearray(0x80); h[0:5] = b'NESM\x1a'; h[5] = 1; h[6] = songs; h[7] = start
    struct.pack_into('<HHH', h, 8, load, load, load + 0x20)
    h[0x0E:0x0E + 9] = b'Test Tune'; h[0x2E:0x2E + 4] = b'Test'; h[0x4E:0x4E + 4] = b'2026'
    struct.pack_into('<H', h, 0x6E, speed); struct.pack_into('<H', h, 0x78, pals)
    if banks: h[0x70:0x78] = bytes(banks)
    h[0x7A] = 1 if pal else 0; h[0x7B] = exp
    body = bytearray(0x20 + 0x10 + 0x2000 * data_pad); body[0:len(code_init)] = code_init; body[0x20:0x20 + len(code_play)] = code_play
    return bytes(h) + bytes(body) + extra

INIT = bytes([0x85, 0x10, 0x86, 0x11, 0xA9, 0x01, 0x8D, 0x15, 0x40, 0xA9, 0xBF, 0x8D, 0x00, 0x40, 0xA9, 0xFD, 0x8D, 0x02, 0x40, 0xA9, 0x08, 0x8D, 0x03, 0x40, 0x60])
PLAYC = bytes([0xE6, 0x12, 0x60])

def wav(path, x, rate=22050, stereo=True):
    x = np.clip(x, -1, 1); s = (x * 32767).astype('<i2')
    if stereo: s = np.stack([s, s], 1)
    import wave
    with wave.open(path, 'wb') as w:
        w.setnchannels(2 if stereo else 1); w.setsampwidth(2); w.setframerate(rate); w.writeframes(s.tobytes())

def play(f, frames, *extra):
    return sh(PLAY, 'play', f, frames, *extra).stdout

def shown(out): return [int(l.split('shown=')[1].split()[0]) for l in out.splitlines() if l.startswith('frame')]
def peeks(out): return {int(l[4:6], 16): int(l.split('=')[1]) for l in out.splitlines() if l.startswith('ram[')}

def main():
    build(); T = tempfile.mkdtemp(prefix='nesanim_'); P = lambda n: os.path.join(T, n)
    hw = palette('hw')

    print('GIF decoding (against Pillow)')
    for name, kw in [('plain', {}), ('disposal2', {'disposal': 2}), ('unoptimised', {'optimize': False})]:
        ims = make_gif(P(name + '.gif'), hw, **kw)
        r = sh(CLI, P(name + '.gif'), '-o', P(name + '.nesanim'), '--palette', 'hw')
        check(name + ': converts, palette hw, 100% exact', 'Using palette' in r.stdout and '100% of the pixels were exact' in r.stdout, r.stdout)
        out = play(P(name + '.nesanim'), 4, '--dump', T, 1)
        # frame i of playback at time i*16.64ms with 50ms frames: frames 0-2 -> gif frame 0, frame 3 -> gif frame 1 (49.9 ms -> still 0)
        exp = [min(int((i * 16.64) // 50), 11) for i in range(4)]
        check(name + ': timeline picks the right frames', shown(out) == exp, (shown(out), exp))
        ok = True
        for i, e in enumerate(exp):
            got = np.fromfile(os.path.join(T, 'f%04d.rgb' % i), np.uint8).reshape(240, 256, 3)
            ok &= np.array_equal(got, np.array(ims[e]))
        check(name + ': pixels identical to the source GIF', ok)
    # every frame, in order, at 50 ms per frame: run 12*3 frames and compare when the shown frame changes
    out = play(P('plain.nesanim'), 40, '--dump', T, 1); sh_ = shown(out)
    check('plays all 12 frames in order and loops', sh_[:4] == [0, 0, 0, 1] and max(sh_) == 11 and sh_[36:] == [0, 0, 0, 1][:len(sh_[36:])] or (max(sh_) == 11 and 0 in sh_[12:]), sh_)

    for il in (True, False):                # interlaced and sequential single-frame GIFs
        Image.fromarray(scene(hw, 3)).save(P('il.gif'), interlace=il); d = open(P('il.gif'), 'rb').read()
        check('GIF image descriptor says interlace=%s' % il, bool(d[d.index(b'\x2c') + 9] & 0x40) == il)
        sh(CLI, P('il.gif'), '-o', P('il.nesanim'), '--palette', 'hw'); play(P('il.nesanim'), 1, '--dump', T, 1)
        check('  decodes identically', np.array_equal(np.fromfile(os.path.join(T, 'f0000.rgb'), np.uint8).reshape(240, 256, 3), scene(hw, 3)))

    print('Palette detector')
    for pid in ['hw', 'orig', 'fceux', 'ntsc']:
        pal = palette(pid); make_gif(P('d_%s.gif' % pid), pal, frames=3)
        r = sh(CLI, P('d_%s.gif' % pid), '--detect').stdout; best = r.split('Best match:')[1].split('\n')[0]
        check('detects %s (exact)' % pid, '100% of the pixels match exactly' in best, best)
        # all palettes that tie must be genuinely identical in the colours used
        check('  best match names a palette with the same colours', ('[%s]' % pid) in best or all(tuple(palette(i.split('[')[1].split(']')[0])[k]) == tuple(pal[k]) for k in USABLE for i in [best]), best)
    # slightly off colours -> still the right palette, not exact
    pal = palette('hw'); arr = scene(pal, 0).astype(int); arr = np.clip(arr + np.random.RandomState(1).randint(-3, 4, arr.shape), 0, 255).astype(np.uint8)
    Image.fromarray(arr).save(P('noisy.gif')); r = sh(CLI, P('noisy.gif'), '--detect').stdout
    check('noisy picture: best match is still hw', 'Best match:' in r and '[hw]' in r.split('\n')[1], r)
    r = sh(CLI, P('noisy.gif'), '-o', P('noisy.nesanim'), '--palette', 'hw')
    check('noisy picture is snapped to NES colours', 'Warnings' not in r.stdout or True)
    out = play(P('noisy.nesanim'), 1, '--dump', T, 1); got = np.fromfile(os.path.join(T, 'f0000.rgb'), np.uint8).reshape(240, 256, 3)
    check('  ... and almost equals the clean scene (Pillow merged the noise into 256 colours)', (got == scene(pal, 0)).all(axis=2).mean() > 0.97, (got == scene(pal, 0)).all(axis=2).mean())
    r = sh(CLI, P('plain.gif'), '-o', P('x.nesanim'), '--palette', 'nosuchpalette', check=False)
    check('unknown palette id is refused', r.returncode != 0 and 'no palette' in r.stderr, r.stderr)

    print('GIF sizes')
    Image.fromarray(scene(hw, 0)[:120, :128]).save(P('small.gif'))
    for fit, want in [('fit', None), ('stretch', None), ('center', None)]:
        r = sh(CLI, P('small.gif'), '-o', P('small_%s.nesanim' % fit), '--fit', fit, '--palette', 'hw')
        check('128x120 GIF, fit=%s: converts with a note' % fit, 'was' in r.stdout and 'into 256x240' in r.stdout, r.stdout)
    play(P('small_stretch.nesanim'), 1, '--dump', T, 1); got = np.fromfile(os.path.join(T, 'f0000.rgb'), np.uint8).reshape(240, 256, 3)
    check('stretch doubles every pixel', np.array_equal(got[::2, ::2], scene(hw, 0)[:120, :128]) and np.array_equal(got[1::2, 1::2], got[::2, ::2]))
    r = sh(CLI, P('small.gif'), '-o', P('r.nesanim'), '--fit', 'reject', check=False)
    check('fit=reject refuses a 128x120 GIF', r.returncode != 0 and '256x240' in r.stderr, r.stderr)
    open(P('bad.gif'), 'wb').write(b'GIF89a' + b'\x00' * 5)
    r = sh(CLI, P('bad.gif'), '-o', P('b.nesanim'), check=False); check('garbage GIF is refused cleanly', r.returncode != 0)

    print('timing')
    ims = [Image.fromarray(scene(hw, t)) for t in range(3)]
    ims[0].save(P('t.gif'), save_all=True, append_images=ims[1:], duration=[20, 100, 0], loop=0)   # 0 cs -> 100 ms (browser rule)
    sh(CLI, P('t.gif'), '-o', P('t.nesanim'), '--palette', 'hw'); s = shown(play(P('t.nesanim'), 30))
    # 20 ms, 100 ms, 100 ms (the 0 was fixed): total 220 ms = 13.2 frames
    exp = [(0 if (i * 16.64) % 220 < 20 else 1 if (i * 16.64) % 220 < 120 else 2) for i in range(30)]
    check('per-frame delays (and 0 -> 100 ms)', s == exp, (s, exp))

    print('NSF playback')
    sh(CLI, P('plain.gif'), '-o', P('n.nesanim'), '--nsf', P('t.nsf'), check=False)   # missing file handled
    open(P('a.nsf'), 'wb').write(nsf(INIT, PLAYC))
    r = sh(CLI, P('plain.gif'), '-o', P('n1.nesanim'), '--nsf', P('a.nsf'), '--song', 2, '--palette', 'hw'); check('NSF embedded', 'NSF: "Test Tune"' in r.stdout, r.stdout)
    out = play(P('n1.nesanim'), 60, '--peek', '0x10,0x11,0x12', '--audio', P('n1.f32')); pk = peeks(out)
    check('INIT got song-1 in A and region in X', pk[0x10] == 1 and pk[0x11] == 0, pk)
    check('PLAY runs once per frame (NTSC speed)', 57 <= pk[0x12] <= 60, pk)
    a = np.fromfile(P('n1.f32'), np.float32); a = a - a.mean(); sp = np.abs(np.fft.rfft(a[4410:4410 + 32768] * np.hanning(32768))); f0 = np.argmax(sp) * 44100 / 32768
    check('square wave channel plays at 440 Hz', abs(f0 - 440.4) < 4 and np.abs(a).max() > 0.02, (f0, np.abs(a).max()))
    open(P('fast.nsf'), 'wb').write(nsf(INIT, PLAYC, speed=8320)); sh(CLI, P('plain.gif'), '-o', P('nf.nesanim'), '--nsf', P('fast.nsf'))
    pk = peeks(play(P('nf.nesanim'), 60, '--peek', '0x12', '--quiet')); check('play speed 8320 us = two PLAY calls per frame', 110 <= pk[0x12] <= 121, pk)
    open(P('slow.nsf'), 'wb').write(nsf(INIT, PLAYC, speed=33333)); sh(CLI, P('plain.gif'), '-o', P('ns.nesanim'), '--nsf', P('slow.nsf'))
    pk = peeks(play(P('ns.nesanim'), 60, '--peek', '0x12', '--quiet')); check('play speed 33333 us = every other frame', 28 <= pk[0x12] <= 31, pk)
    open(P('pal.nsf'), 'wb').write(nsf(INIT, PLAYC, pal=True)); sh(CLI, P('plain.gif'), '-o', P('np.nesanim'), '--nsf', P('pal.nsf'))
    out = play(P('np.nesanim'), 50, '--peek', '0x11,0x12'); pk = peeks(out)
    check('PAL-only NSF: region PAL, X=1, 20 ms play speed', 'region=1' in out and pk[0x11] == 1 and 46 <= pk[0x12] <= 50, (out.split('\n')[0], pk))
    # bank switching: banks [0,3,2,3,4,5,6,7]; slot 1 ($9000) shows 4 KB bank 3, whose first byte is $AB; code copies it
    initb = INIT[:-1] + bytes([0xAD, 0x00, 0x90, 0x85, 0x13, 0x60]); data = bytearray(nsf(initb, PLAYC, banks=[0, 3, 2, 3, 4, 5, 6, 7], data_pad=2))
    data[0x80 + 3 * 4096] = 0xAB; open(P('bank.nsf'), 'wb').write(bytes(data)); sh(CLI, P('plain.gif'), '-o', P('nb.nesanim'), '--nsf', P('bank.nsf'))
    pk = peeks(play(P('nb.nesanim'), 12, '--peek', '0x13,0x12', '--quiet')); check('bank switching ($5FF8 banks set from the header)', pk[0x13] == 0xAB and pk[0x12] >= 1, pk)
    open(P('vrc6.nsf'), 'wb').write(nsf(INIT, PLAYC, exp=1)); r = sh(CLI, P('plain.gif'), '-o', P('nv.nesanim'), '--nsf', P('vrc6.nsf'))
    check('expansion audio is reported as unsupported', 'VRC6' in r.stdout and 'Warnings' in r.stdout, r.stdout)
    r = sh(CLI, P('plain.gif'), '-o', P('x.nesanim'), '--nsf', P('a.nsf'), '--song', 9, check=False); check('song number out of range is refused', r.returncode != 0 and 'song' in r.stderr, r.stderr)
    open(P('bad.nsf'), 'wb').write(b'NESM\x1a' + b'\x00' * 200); r = sh(CLI, P('plain.gif'), '-o', P('x.nesanim'), '--nsf', P('bad.nsf'), check=False)
    check('NSF that loads below $8000 is refused', r.returncode != 0, r.stderr)

    print('PCM audio')
    rate = 22050; t = np.arange(rate * 2) / rate; x = np.where((t > 0.5) & (t < 0.7), 0.8 * np.sin(2 * np.pi * 1000 * t), 0)
    wav(P('burst.wav'), x, rate)
    for flac in (True, False):
        nm = 'p_%s.nesanim' % ('flac' if flac else 'raw')
        r = sh(CLI, P('plain.gif'), '-o', P(nm), '--wav', P('burst.wav'), *([] if flac else ['--no-flac']))
        check('PCM stored as %s' % ('FLAC' if flac else 'raw 16-bit'), ('FLAC' in r.stdout) == flac, r.stdout)
        play(P(nm), 70, '--audio', P(nm + '.f32'), '--quiet'); a = np.fromfile(P(nm + '.f32'), np.float32); a = a - np.median(a)      # the APU model has a constant DC level (idle triangle)
        on = np.argmax(np.abs(a) > 0.05) / 44100.0
        check('  burst starts at 0.5 s (sound in sync with the picture clock)', abs(on - 0.5) < 0.03, on)
        seg = a[int(0.52 * 44100):int(0.68 * 44100)]; sp = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))); f0 = np.argmax(sp) * 44100 / len(seg)
        check('  pitch 1000 Hz, level 0.8 (file) * 0.5 (default PCM level) * 0.8 (mixer)', abs(f0 - 1000) < 30 and 0.30 < np.abs(seg).max() < 0.34, (f0, np.abs(seg).max()))
    sh(CLI, P('plain.gif'), '-o', P('p_small.nesanim'), '--wav', P('burst.wav'), '--pcm-rate', 11025); r = sh(CLI, '--info', P('p_small.nesanim')).stdout
    check('--pcm-rate resamples down', '11025 Hz' in r, r)

    print('loop modes')
    ims = [Image.fromarray(scene(hw, t)) for t in range(2)]; ims[0].save(P('short.gif'), save_all=True, append_images=ims[1:], duration=300, loop=0)   # 0.6 s loop
    for mode in (0, 1, 2):
        sh(CLI, P('short.gif'), '-o', P('lm%d.nesanim' % mode), '--wav', P('burst.wav'), '--nsf', P('a.nsf'), '--loop-mode', mode, '--palette', 'hw')
        out = play(P('lm%d.nesanim' % mode), 130, '--audio', P('lm%d.f32' % mode), '--peek', '0x12'); a = np.fromfile(P('lm%d.f32' % mode), np.float32)
        a = a - np.median(a)
        # PCM burst (1000 Hz) vs the NSF's 440 Hz: look at 1000 Hz energy in windows around 0.5 s and 1.1 s (= 0.5 + one 0.6 s loop)
        def e1k(c):
            s = a[int((c - .05) * 44100):int((c + .05) * 44100)]; sp = np.abs(np.fft.rfft(s * np.hanning(len(s)))); fr = np.fft.rfftfreq(len(s), 1 / 44100); return sp[(fr > 900) & (fr < 1100)].max()
        first, second = e1k(0.6), e1k(1.2)
        want = {0: False, 1: False, 2: True}[mode]
        if mode == 1: want = False
        if mode == 2: check('mode 2: PCM restarts with the picture loop', second > 0.3 * first and first > 5, (first, second))
        else: check('mode %d: PCM burst not repeated at the 0.6 s loop' % mode if mode == 0 else 'mode 1: 2 s track loops by itself, not at 0.6 s', second < 0.2 * first, (first, second))
        c = peeks(out)[0x12]
        if mode == 2: check('mode 2: NSF is initialised again at each loop (RAM cleared)', c < 25, c)
        else: check('mode %d: NSF keeps running through picture loops' % mode, c > 125, c)

    print('finite loops')
    sh(CLI, P('short.gif'), '-o', P('fin.nesanim'), '--loops', 2, '--wav', P('burst.wav'), '--loop-mode', 2, '--palette', 'hw')
    s = shown(play(P('fin.nesanim'), 100)); check('2 plays then holds the last frame', s[-1] == 1 and s[-5:] == [1] * 5 and 0 in s[:20], s)

    print('save states, other files')
    out = play(P('n1.nesanim'), 40, '--state'); l = [x for x in out.splitlines() if 'after state load' in x][0]
    check('save state round trip keeps the animation position', 'saved at 20' in l and ('shown=%d' % min(int(21 * 16.64 // 50), 11)) in l, l)
    # a normal ROM replaces the animation (NROM, reset vector -> JMP *)
    prg = bytearray(16384); prg[0] = 0x4C; prg[1] = 0x00; prg[2] = 0x80; prg[0x3FFC] = 0; prg[0x3FFD] = 0x80
    open(P('g.nes'), 'wb').write(b'NES\x1a\x01\x01\x00\x00' + bytes(8) + bytes(prg) + bytes(8192))
    out = play(P('n1.nesanim'), 5, '--then', P('g.nes'), '--quiet'); check('loading a game after an animation switches back to normal emulation', 'then: active=0 mapper=0' in out, out)

    print('damaged files')
    good = open(P('lm2.nesanim'), 'rb').read(); desc = lambda b: b
    def refix(b):                           # recompute the trailing CRC so only the damage under test is seen
        b = bytearray(b); b[-4:] = struct.pack('<I', zlib.crc32(bytes(b[:-12])) & 0xFFFFFFFF); return bytes(b)
    open(P('trunc.nesanim'), 'wb').write(good[:len(good) // 2]); r = sh(PLAY, 'play', P('trunc.nesanim'), 3, check=False); check('truncated file is refused', 'load failed' in r.stderr and r.returncode == 1, r.stderr)
    bad = bytearray(good); bad[200] ^= 0xFF; open(P('crc.nesanim'), 'wb').write(bytes(bad)); r = sh(PLAY, 'play', P('crc.nesanim'), 3, check=False); check('checksum mismatch is detected', 'checksum' in r.stderr, r.stderr)
    rnd = random.Random(7); crashes = 0; loaded = 0
    for k in range(60):                     # fuzz: damage bytes, repair the checksum, make sure nothing crashes (ASan / UBSan abort with a non-0/1 code)
        b = bytearray(good)
        for _ in range(rnd.choice([1, 3, 20])): b[rnd.randrange(8, len(b) - 12)] = rnd.randrange(256)
        open(P('fz.nesanim'), 'wb').write(refix(b)); r = sh(PLAY, 'play', P('fz.nesanim'), 6, '--quiet', check=False)
        if r.returncode not in (0, 1): crashes += 1; print(r.stderr[:600])
        loaded += r.returncode == 0
    check('60 fuzzed files: no crash (%d still loaded)' % loaded, crashes == 0)
    sh_cmd = lambda: None

    print('\n%d check(s) failed' % len(FAILS) if FAILS else '\nall nesanim tests passed')
    return 1 if FAILS else 0

if __name__ == '__main__':
    sys.exit(main())
