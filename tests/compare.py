#!/usr/bin/env python3
"""Runs the original JS (node) and the C++ port on generated ROMs and diffs per-frame traces and audio."""
import subprocess, sys, os, struct
import numpy as np
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADLESS = '/tmp/headless'
def run(kind, name, seed, frames, region='ntsc', extra=''):
    rom = f'/tmp/cmp_{kind}_{name}_{seed}.nes'
    subprocess.check_call([sys.executable, f'{ROOT}/tools/mkrom.py', kind, name, str(seed), rom])
    tag = f'{kind}_{name}_{seed}_{region}_{extra or "x"}'
    r, c = f'/tmp/r_{tag}', f'/tmp/c_{tag}'
    subprocess.run(['timeout', '250', 'node', f'{ROOT}/ref/run_ref.js', rom, str(frames), r, region, extra], check=True, capture_output=True)
    subprocess.run([HEADLESS, rom, str(frames), c, region, extra], check=True, capture_output=True)
    a = open(r + '.trace').read().splitlines(); b = open(c + '.trace').read().splitlines()
    first = None
    for i, (x, y) in enumerate(zip(a, b)):
        if x != y: first = i; break
    if first is None and len(a) != len(b): first = min(len(a), len(b))
    au = np.fromfile(r + '.audio', dtype=np.float32); bu = np.fromfile(c + '.audio', dtype=np.float32)
    amax = float(np.max(np.abs(au - bu))) if len(au) == len(bu) and len(au) else (-1 if len(au) != len(bu) else 0)
    ok = first is None and (amax <= 1e-4 and amax >= 0)
    print(('PASS' if ok else 'FAIL'), tag, 'frames=%d' % frames, 'audio_maxdiff=%s' % amax, '' if first is None else f'first_trace_diff@frame {first}')
    if first is not None and first < len(a):
        print('   js :', a[first]); print('   cpp:', b[first])
    return ok
if __name__ == '__main__':
    kinds = sys.argv[1].split(',') if len(sys.argv) > 1 else ['fuzz']
    names = sys.argv[2].split(',') if len(sys.argv) > 2 else ['nrom']
    seeds = [int(s) for s in sys.argv[3].split(',')] if len(sys.argv) > 3 else [1]
    frames = int(sys.argv[4]) if len(sys.argv) > 4 else 120
    region = sys.argv[5] if len(sys.argv) > 5 else 'ntsc'
    extra = sys.argv[6] if len(sys.argv) > 6 else ''
    bad = 0
    for k in kinds:
        for n in names:
            for s in seeds:
                bad += 0 if run(k, n, s, frames, region, extra) else 1
    sys.exit(1 if bad else 0)
