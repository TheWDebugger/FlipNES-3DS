#!/usr/bin/env python3
"""wav2studybox - turn a recording of a Fukutake Study Box cassette into a .studybox file for FlipNES.

    python3 tools/wav2studybox.py tape.wav                      ->  tape.studybox
    python3 tools/wav2studybox.py tape.wav -o lesson1.studybox --flac
    python3 tools/wav2studybox.py tape.wav --report              (decode and report only, write nothing)

Needs Python 3 and numpy (and ffmpeg only for --flac).

What the input has to be
  A stereo WAV of the cassette (PCM 8/16/24/32-bit or float, 44.1 kHz or better; 22 kHz is too coarse to time the bits). A real tape has the
  lesson DATA on the RIGHT channel (4800 bit/s MFM) and the narration AUDIO on the LEFT. Use --data-channel / --audio-channel if yours is the other
  way round.  If a stereo file yields no pages on the data channel the other channel is tried automatically.
  A mono file has no separate narration: pick --audio-file with a matching recording, or the .studybox gets a silent audio track.

What it does
  1. finds every transition in the data channel (hysteresis + zero-crossing refinement, DC and level drift removed),
  2. measures the transition spacing and follows the tape speed (wow/flutter),
  3. finds each page: a long run of 0 bits (a steady ~2400 Hz tone, the "lead-in") ended by a single 1 bit,
  4. decodes the MFM bits that follow: each byte is a 0 start bit then 8 data bits, MSB first; the page ends where the next lead-in begins
     (or the signal stops / framing breaks),
  5. writes PAGE chunks (with the sample offsets of lead-in and data) and an AUDI chunk with the narration, in the NESdev ".studybox" format.

Honest limits (nothing here has been run on a real Fukutake tape - none was available):
  * A zero run is the same on tape whether it is lead-in or zero bytes inside a page (e.g. padding), so a page is split at any run of at least
    --leadin-bits zero bits (default 1500 = 0.31 s). If you get pages that are far too short, raise it; if separate pages are merged, lower it.
    Zero bytes at the very end of a page are indistinguishable from the start of the next lead-in and are dropped.
  * The packet checksums on the tape are not checked (the packet layout is not part of this tool); the report shows MFM clock-rule violations and
    framing errors instead, which are good indicators of a bad read. A page that hits a bad spot is cut there.
"""
import argparse, os, shutil, struct, subprocess, sys, tempfile
import numpy as np

BPS = 4800.0

# ---------------------------------------------------------------------------------------------------------- WAV
class Wav:
    """Minimal WAV reader. Keeps 16-bit data as a zero-copy int16 view; everything else is converted to float32 once."""
    def __init__(self, path):
        with open(path, 'rb') as f: d = f.read()
        if d[:4] != b'RIFF' or d[8:12] != b'WAVE': raise SystemExit('%s is not a RIFF/WAVE file' % path)
        p, fmt, data = 12, None, None
        while p + 8 <= len(d):
            ck, ln = d[p:p + 4], struct.unpack_from('<I', d, p + 4)[0]; body = p + 8
            if ck == b'fmt ': fmt = struct.unpack_from('<HHIIHH', d, body); ext = d[body + 24:body + 26] if ln >= 26 else b''
            elif ck == b'data':
                if ln == 0 or ln == 0xFFFFFFFF or body + ln > len(d): ln = len(d) - body      # streamed / truncated files
                data = d[body:body + ln]; break
            p = body + ln + (ln & 1)
        if fmt is None or data is None: raise SystemExit('no fmt/data chunk found in %s' % path)
        tag, ch, rate, _, _, bits = fmt
        if tag == 0xFFFE and len(ext) == 2: tag = struct.unpack('<H', ext)[0]
        if not ((tag == 1 and bits in (8, 16, 24, 32)) or (tag == 3 and bits in (32, 64))): raise SystemExit('unsupported WAV encoding (format %d, %d bit)' % (tag, bits))
        self.rate, self.ch, self.bits = rate, ch, bits
        bps = bits // 8; n = len(data) // (bps * ch); data = data[:n * bps * ch]; self.frames = n
        if tag == 1 and bits == 16: self.a = np.frombuffer(data, '<i2').reshape(n, ch); self.f = None
        else:
            if tag == 3: a = np.frombuffer(data, '<f4' if bits == 32 else '<f8').astype(np.float32)
            elif bits == 8: a = (np.frombuffer(data, np.uint8).astype(np.float32) - 128.0) / 128.0
            elif bits == 24:
                b = np.frombuffer(data, np.uint8).reshape(-1, 3).astype(np.int32); a = ((b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16) << 8 >> 8).astype(np.float32) / 8388608.0   # sign-extend
            else: a = np.frombuffer(data, '<i4').astype(np.float32) / 2147483648.0
            self.f = a.reshape(n, ch); self.a = None
    def chunk(self, c, lo, hi):
        """float32 samples of channel c in [lo, hi)"""
        return (self.a[lo:hi, c].astype(np.float32) / 32768.0) if self.a is not None else self.f[lo:hi, c]
    def pcm16(self, c):
        if self.a is not None: return np.ascontiguousarray(self.a[:, c])
        return np.clip(np.rint(self.f[:, c] * 32768.0), -32768, 32767).astype('<i2')

def wav_bytes(pcm16, rate):
    pcm = pcm16.astype('<i2').tobytes()
    return b'RIFF' + struct.pack('<I', 36 + len(pcm)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 1, rate, rate * 2, 2, 16) + b'data' + struct.pack('<I', len(pcm)) + pcm

# ------------------------------------------------------------------------------------------------- edge finding
def _mavg(x, w):
    """centred moving average with the same length (edges use what is available)"""
    w = max(1, int(w)); c = np.concatenate(([0.0], np.cumsum(x, dtype=np.float64))); n = len(x); i = np.arange(n)
    lo = np.clip(i - w // 2, 0, n); hi = np.clip(i + (w - w // 2), 0, n)
    return ((c[hi] - c[lo]) / np.maximum(hi - lo, 1)).astype(np.float32)

def _edges_chunk(x, rate, floor):
    """Sample positions (float, relative to the chunk) where the signal crosses its own zero line, noise-proofed by a Schmitt trigger."""
    n = len(x)
    if n < 8: return np.empty(0)
    y = x - _mavg(x, 0.05 * rate)                                            # remove DC offset and slow drift
    env = _mavg(np.abs(y), 0.02 * rate)                                      # follow level changes (tape dropouts, azimuth, volume)
    thr = np.maximum(0.3 * env, floor)
    mark = (y > thr).astype(np.int8) - (y < -thr).astype(np.int8)
    idx = np.where(mark != 0, np.arange(n), 0); np.maximum.accumulate(idx, out=idx); state = mark[idx]
    flips = np.nonzero((state[1:] != state[:-1]) & (state[1:] != 0) & (state[:-1] != 0))[0] + 1     # +1 <-> -1 only
    if len(flips) == 0: return np.empty(0)
    s = y > 0; zc = np.nonzero(s[1:] != s[:-1])[0]                           # zero crossing between j and j+1
    pos = np.searchsorted(zc, flips) - 1; ok = pos >= 0
    flips, pos = flips[ok], pos[ok]; j = zc[pos]
    ok = j >= np.concatenate(([-1], flips[:-1]))                              # the crossing must lie after the previous flip
    j = j[ok]; t = j + y[j] / (y[j] - y[j + 1])
    return t.astype(np.float64)

def find_edges(wav, ch, chunk_sec=60.0):
    rate, N = wav.rate, wav.frames; pad = int(0.25 * rate); step = int(chunk_sec * rate)
    sub = np.abs(wav.chunk(ch, 0, N)[::37]) if N < 40_000_000 else np.abs(wav.chunk(ch, 0, N)[::97])
    if len(sub) == 0: return np.empty(0)
    floor = float(max(0.08 * np.percentile(sub, 99), 1e-4))                   # below this nothing is a transition
    out = []
    for start in range(0, N, step):
        end = min(N, start + step); lo = max(0, start - pad); hi = min(N, end + pad)
        t = _edges_chunk(wav.chunk(ch, lo, hi), rate, floor) + lo
        out.append(t[(t >= start) & (t < end)])
    return np.concatenate(out) if out else np.empty(0)

# ---------------------------------------------------------------------------------------------------- MFM decode
class Page:
    def __init__(self): self.lead = 0.0; self.data = 0.0; self.bytes = b''; self.leadbits = 0; self.clock_err = 0; self.frame_err = 0; self.cut = ''; self.note = ''

def classify(te, rate):
    """For every interval between transitions: its length in half bit cells (2, 3 or 4 in MFM) and whether it is a believable one."""
    dt = np.diff(te); H0 = rate / BPS / 2
    n0 = np.rint(dt / H0); good0 = (n0 >= 2) & (n0 <= 4) & (np.abs(dt / H0 - n0) < 0.4)
    est = np.where(good0, dt / np.maximum(n0, 1), 0.0)
    W = 129; k = np.ones(W)
    num = np.convolve(est, k, 'same'); den = np.convolve(good0.astype(float), k, 'same')
    H = np.where(den > 8, num / np.maximum(den, 1), H0)                      # local tape speed (half cell, in samples)
    H = np.clip(H, 0.8 * H0, 1.2 * H0)
    r = dt / H; n = np.rint(r).astype(np.int64); good = (n >= 2) & (n <= 4) & (np.abs(r - n) < 0.35)
    return dt, n, good, H

def decode(te, rate, leadin_bits):
    if len(te) < 100: return []
    dt, n, good, H = classify(te, rate)
    tone = good & (n == 2)
    d = np.diff(np.concatenate(([0], tone.astype(np.int8), [0])))
    starts, ends = np.nonzero(d == 1)[0], np.nonzero(d == -1)[0]             # tone[j] True for j in [s, e)  ->  edges s..e are tone transitions
    runs = [(int(s), int(e)) for s, e in zip(starts, ends) if e - s + 1 >= leadin_bits]
    pages = []
    for ri, (s, e) in enumerate(runs):
        if e >= len(n) or not good[e] or n[e] != 3: continue                 # the lead-in must end in the single 1 bit (spacing of 1.5 cells)
        pg = Page(); T = 2.0 * H[e]
        pg.lead = float(te[s]); pg.data = float(te[e + 1] + T / 2); pg.leadbits = e - s + 2
        nxt = runs[ri + 1][0] if ri + 1 < len(runs) else None
        # edges of the data region: from the terminator (index e+1) up to the first bad interval or the next lead-in
        last = (nxt if nxt is not None else len(te) - 1)
        bad = np.nonzero(~good[e + 1:last])[0]
        if len(bad):
            stop = e + 1 + int(bad[0]); gap = dt[stop] / H[stop]
            if gap > 50: pg.note = 'ends in silence'                                    # the signal stopped: a normal end of a page
            else: pg.cut = 'unreadable transition spacing %.2f s into the data' % ((te[stop] - te[e + 1]) / rate)
        else: stop = last
        E = np.arange(e + 1, stop + 1)                                       # edge indices; the transition at `stop` closes the last cell
        nn = n[e + 1:stop]
        p = np.concatenate(([0], np.cumsum(nn)))
        if len(p) < 3: pages.append(pg); continue
        M = int(p[-1] // 2) + 1; bits = np.zeros(M, np.uint8)
        data_slot = (p % 2 == 0); bits[p[data_slot] // 2] = 1                # a transition in the middle of a cell = 1
        # MFM rule check: a clock transition (start of cell m) exists exactly when bit[m-1] == 0 and bit[m] == 0
        clk = np.zeros(M + 1, np.uint8); clk[(p[~data_slot] + 1) // 2] = 1
        m = np.arange(1, M); expect = ((bits[m - 1] == 0) & (bits[m] == 0)).astype(np.uint8); pg.clock_err = int(np.count_nonzero(clk[m] != expect))
        payload = bits[1:]
        r = len(payload) % 9
        if r and payload[len(payload) - r:].any(): payload = np.concatenate((payload, np.zeros(9 - r, np.uint8)))   # a last byte cut short by the lead-in / silence: the missing cells were 0s (no transitions)
        nb = len(payload) // 9
        if nb:
            g = payload[:nb * 9].reshape(nb, 9); badframe = np.nonzero(g[:, 0] != 0)[0]
            if len(badframe): nb = int(badframe[0]); pg.frame_err = 1; pg.cut = pg.cut or 'framing error (start bit was not 0) at byte %d' % nb
            pg.bytes = np.packbits(g[:nb, 1:], axis=1).reshape(-1).tobytes() if nb else b''
        pages.append(pg)
    return pages

# ------------------------------------------------------------------------------------------------------ output
def build_studybox(pages, audio_kind, audio_bytes):
    out = bytearray(b'STBX' + struct.pack('<II', 4, 0x100))
    for g in pages:
        body = struct.pack('<II', int(round(g.lead)), int(round(g.data))) + g.bytes
        out += b'PAGE' + struct.pack('<I', len(body)) + body
    out += b'AUDI' + struct.pack('<II', 4 + len(audio_bytes), audio_kind) + audio_bytes
    return bytes(out)

def convert(path, args, log=print):
    w = Wav(path)
    log('%s: %d Hz, %d channel(s), %d-bit, %.1f s' % (os.path.basename(path), w.rate, w.ch, w.bits, w.frames / w.rate))
    if w.rate < 32000: log('WARNING: %d Hz is too low to time 4800 bit/s MFM reliably; record or resample at 44100 Hz or more.' % w.rate)
    dch = args.data_channel if args.data_channel is not None else (1 if w.ch >= 2 else 0)
    cands = [dch] + [c for c in range(w.ch) if c != dch]
    pages = []; used = dch
    for c in cands:
        te = find_edges(w, c); pages = decode(te, w.rate, args.leadin_bits); used = c
        log('data channel %d: %d transitions, %d page(s) found' % (c, len(te), len(pages)))
        if pages or args.data_channel is not None: break
    if not pages: raise SystemExit('No pages found. Is this a Study Box recording? (Check the channels; lower --leadin-bits if the lead-in tone is short.)')
    # audio track
    if args.audio_file:
        raw = open(args.audio_file, 'rb').read(); ext = os.path.splitext(args.audio_file)[1].lower()
        kind = {'.wav': 0, '.flac': 1, '.ogg': 2, '.mp3': 3}.get(ext); 
        if kind is None: raise SystemExit('--audio-file must be .wav, .flac, .ogg or .mp3')
        akind, abytes = kind, raw
    else:
        ach = args.audio_channel if args.audio_channel is not None else next((c for c in range(w.ch) if c != used), None)
        if ach is not None and ach >= w.ch: raise SystemExit('--audio-channel %d does not exist' % ach)
        pcm = w.pcm16(ach) if ach is not None else np.zeros(w.frames, '<i2')
        log('narration from channel %d' % ach if ach is not None else 'no narration channel (mono input): the audio track will be silent')
        wavb = wav_bytes(pcm, w.rate)
        if args.flac:
            ff = shutil.which('ffmpeg')
            if not ff: raise SystemExit('--flac needs ffmpeg on the PATH')
            with tempfile.TemporaryDirectory() as td:
                a, b = os.path.join(td, 'a.wav'), os.path.join(td, 'a.flac'); open(a, 'wb').write(wavb)
                subprocess.run([ff, '-y', '-loglevel', 'error', '-i', a, b], check=True); akind, abytes = 1, open(b, 'rb').read()
        else: akind, abytes = 0, wavb
    tot = 0
    for i, g in enumerate(pages):
        tot += len(g.bytes)
        log('  page %2d  lead-in %8.2f s (%d bits)  data %8.2f s  %6d bytes  clock errors %d%s' % (i + 1, g.lead / w.rate, g.leadbits, g.data / w.rate, len(g.bytes), g.clock_err, '  CUT: ' + g.cut if g.cut else ('  (' + g.note + ')' if g.note else '')))
    bad = sum(1 for g in pages if g.cut or g.clock_err)
    log('%d pages, %d bytes of data; %d page(s) with problems' % (len(pages), tot, bad))
    return pages, build_studybox(pages, akind, abytes), w

def main(argv=None):
    ap = argparse.ArgumentParser(description='Convert a Study Box cassette recording (.wav) into a .studybox file.')
    ap.add_argument('wav'); ap.add_argument('-o', '--output', help='output file (default: next to the input, .studybox)')
    ap.add_argument('--data-channel', type=int, help='0 = left, 1 = right (default: right for stereo)')
    ap.add_argument('--audio-channel', type=int, help='channel holding the narration (default: the other channel)')
    ap.add_argument('--audio-file', help='use this .wav/.flac/.ogg/.mp3 as the audio track instead (must have the same sample rate and timing as the recording)')
    ap.add_argument('--flac', action='store_true', help='store the narration as FLAC (much smaller; needs ffmpeg)')
    ap.add_argument('--leadin-bits', type=int, default=1500, help='shortest run of 0 bits that counts as a lead-in / page break (default 1500)')
    ap.add_argument('--report', action='store_true', help='decode and report only; write no file')
    a = ap.parse_args(argv)
    pages, blob, w = convert(a.wav, a)
    if not a.report:
        out = a.output or os.path.splitext(a.wav)[0] + '.studybox'; open(out, 'wb').write(blob); print('wrote %s (%.1f MB)' % (out, len(blob) / 1e6))
    return 0

if __name__ == '__main__':
    sys.exit(main())
