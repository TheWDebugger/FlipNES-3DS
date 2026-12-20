#!/usr/bin/env python3
"""Builds a synthetic Study Box self-test: a BIOS and tapes.  None of this is Fukutake code.

    python3 tools/mkstudybox.py OUTDIR [--ffmpeg]

Writes   OUTDIR/selftest_bios.bin           262144 byte "BIOS" (load with File > Load Study Box BIOS)
         OUTDIR/selftest.studybox           tape whose audio track is a WAV (a 440 Hz tone)
and, with --ffmpeg (needs ffmpeg), the same tape with FLAC / Ogg / MP3 audio (selftest_flac.studybox ...).
Also writes OUTDIR/expected.txt, the bytes the BIOS expects to read from each step (used by tests/studybox.cpp).

The BIOS checks ROM and RAM banking, the four nametables and CHR-RAM, then drives the cassette the way the real firmware does
(serial commands on $4202, wait for $4201.6, IRQ on $4202.1, 8-bit decoder on $4202.0, $4200 data) and compares what it read
with a table.  The screen turns GREEN when everything matched and RED when something did not.  Results are also left in RAM:
    $0300-$0304  1 = test passed (ROM bank, RAM A, RAM B, nametables, CHR-RAM)
    $0310-$0316  cassette step result: 0 = ok, 1 = no page found (timeout), 2 = data timeout   (step 6 must be 1: tape end)
    $0321        1 = all passed, 2 = failed        $0320 = $A5 when finished
"""
import os, struct, subprocess, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mkrom import Asm

RATE = 44100
BITS_PER_LEAD = 60
BYTES_PER_PAGE = 24
NPAGES = 6
SEC = 7.0
STEPS = [(0x01, 0), (0x02, 2), (0x41, 1), (0x00, 1), (0xFF, 2), (0x03, 5), (0xFF, None)]   # (command, page expected next; None = past the end)

def page_bytes(p):
    return bytes([0xC5] + [(p * 29 + i * 7 + 3) & 255 for i in range(1, BYTES_PER_PAGE)])

def expected():
    t = bytearray()
    for _, pg in STEPS:
        e = page_bytes(pg)[:12] if pg is not None else b''
        t += e.ljust(16, b'\0')
    return bytes(t)

def build_bios():
    a = Asm(0xC010)
    def L(n): a.label(n)
    def I(m, x=None): a.ins(m, x)
    def fail_jump(label): pass
    # ---- reset ----------------------------------------------------------------------------------
    L('reset'); I('SEI'); I('CLD'); I('LDX', '#$FF'); I('TXS'); I('LDA', '#$40'); I('STA', '$4017'); I('LDA', '#0'); I('STA', '$2000'); I('STA', '$2001')     # $4017.6: no APU frame IRQ, the cartridge IRQ is the tape
    I('TAX'); L('clr'); I('STA', '$0300,x'); I('STA', '$0400,x'); I('INX'); I('BNE', 'clr')
    I('BIT', '$2002'); L('vb'); I('BIT', '$2002'); I('BPL', 'vb'); L('vb2'); I('BIT', '$2002'); I('BPL', 'vb2')   # two vblanks: the PPU ignores writes while it warms up
    # ---- 0: ROM banking ---------------------------------------------------------------------------
    for bank in (3, 15, 0):
        I('LDA', f'#{bank}'); I('STA', '$4201'); I('LDA', '$8000'); I('CMP', f'#${0x80 + bank:02X}'); I('BNE', 'f0')
        I('LDA', '$C000'); I('CMP', '#$80'); I('BNE', 'f0')                    # $C000 stays on bank 0
    I('LDA', '#1'); I('STA', '$0300'); L('f0')
    # ---- 1: RAM A (16 KB: $4400 fixed, $5000 4 KB bank) --------------------------------------------
    I('LDA', '#0'); I('STA', '$4200'); I('LDA', '#$11'); I('STA', '$5000'); I('LDA', '#$77'); I('STA', '$4400')
    I('LDA', '#1'); I('STA', '$4200'); I('LDA', '#$22'); I('STA', '$5000')
    I('LDA', '$4400'); I('CMP', '#$77'); I('BNE', 'f1'); I('LDA', '$5400'); I('CMP', '#0'); I('BNE', 'f1')
    I('LDA', '#0'); I('STA', '$4200'); I('LDA', '$5000'); I('CMP', '#$11'); I('BNE', 'f1'); I('LDA', '$5400'); I('CMP', '#$77'); I('BNE', 'f1')
    I('LDA', '#1'); I('STA', '$4200'); I('LDA', '$5000'); I('CMP', '#$22'); I('BNE', 'f1')
    I('LDA', '#3'); I('STA', '$4200'); I('LDA', '#$44'); I('STA', '$5FFF'); I('LDA', '#2'); I('STA', '$4200'); I('LDA', '$5FFF'); I('CMP', '#0'); I('BNE', 'f1')
    I('LDA', '#3'); I('STA', '$4200'); I('LDA', '$5FFF'); I('CMP', '#$44'); I('BNE', 'f1')
    I('LDA', '#1'); I('STA', '$0301'); L('f1')
    # ---- 2: RAM B (32 KB in 8 KB banks at $6000, selected by $4200 bits 6-7) -----------------------
    I('LDA', '#$00'); I('STA', '$4200'); I('LDA', '#$A1'); I('STA', '$6000')
    I('LDA', '#$40'); I('STA', '$4200'); I('LDA', '#$B2'); I('STA', '$6000')
    I('LDA', '#$C0'); I('STA', '$4200'); I('LDA', '#$D4'); I('STA', '$7FFF')
    I('LDA', '#$00'); I('STA', '$4200'); I('LDA', '$6000'); I('CMP', '#$A1'); I('BNE', 'f2'); I('LDA', '$7FFF'); I('CMP', '#0'); I('BNE', 'f2')
    I('LDA', '#$40'); I('STA', '$4200'); I('LDA', '$6000'); I('CMP', '#$B2'); I('BNE', 'f2')
    I('LDA', '#$C0'); I('STA', '$4200'); I('LDA', '$7FFF'); I('CMP', '#$D4'); I('BNE', 'f2'); I('LDA', '$6000'); I('CMP', '#0'); I('BNE', 'f2')
    I('LDA', '#1'); I('STA', '$0302'); L('f2'); I('LDA', '#0'); I('STA', '$4200')
    # ---- 3: four separate nametables ----------------------------------------------------------------
    for hi, v in ((0x28, 0xC3), (0x2C, 0xD4), (0x20, 0xE5), (0x24, 0xF6)):
        I('LDA', f'#${hi:02X}'); I('STA', '$2006'); I('LDA', '#0'); I('STA', '$2006'); I('LDA', f'#${v:02X}'); I('STA', '$2007')
    for hi, v in ((0x28, 0xC3), (0x2C, 0xD4), (0x20, 0xE5), (0x24, 0xF6), (0x38, 0xC3)):   # $3800 mirrors $2800
        I('LDA', f'#${hi:02X}'); I('STA', '$2006'); I('LDA', '#0'); I('STA', '$2006'); I('LDA', '$2007'); I('LDA', '$2007'); I('CMP', f'#${v:02X}'); I('BNE', 'f3')
    I('LDA', '#1'); I('STA', '$0303'); L('f3')
    # ---- 4: CHR-RAM ---------------------------------------------------------------------------------
    I('LDA', '#$10'); I('STA', '$2006'); I('LDA', '#$00'); I('STA', '$2006'); I('LDA', '#$5A'); I('STA', '$2007'); I('LDA', '#$A5'); I('STA', '$2007')
    I('LDA', '#$10'); I('STA', '$2006'); I('LDA', '#$00'); I('STA', '$2006'); I('LDA', '$2007'); I('LDA', '$2007'); I('CMP', '#$5A'); I('BNE', 'f4')
    I('LDA', '$2007'); I('CMP', '#$A5'); I('BNE', 'f4'); I('LDA', '#1'); I('STA', '$0304'); L('f4')
    # ---- cassette -----------------------------------------------------------------------------------
    I('LDA', '#$3C'); I('STA', '$4202')                                   # drive idle: reset line high, clock high, audio on
    L('r0'); I('LDA', '$4202'); I('AND', '#$40'); I('BEQ', 'r0')           # wait for "ready" (hangs without a tape, like the real BIOS)
    I('LDA', '#$80'); I('STA', '$2000')                                   # NMI on: counts frames in $30
    for i, (cmd, _) in enumerate(STEPS):
        I('LDA', f'#${cmd:02X}'); I('LDX', f'#{i}'); I('JSR', 'do_read')
        if i == 5:
            # audio on for 60 frames, then off for 60 frames ($4202.2)
            I('LDA', '#1'); I('STA', '$0330'); I('LDA', '#0'); I('STA', '$30'); L('p1'); I('LDA', '$30'); I('CMP', '#60'); I('BCC', 'p1')
            I('LDA', '#$38'); I('STA', '$4202'); I('LDA', '#2'); I('STA', '$0330'); I('LDA', '#0'); I('STA', '$30'); L('p2'); I('LDA', '$30'); I('CMP', '#60'); I('BCC', 'p2')
            I('LDA', '#$3C'); I('STA', '$4202'); I('LDA', '#3'); I('STA', '$0330')
    # ---- verify -------------------------------------------------------------------------------------
    I('LDY', '#0'); L('v1'); I('LDA', '$0400,y'); I('CMP', 'table,y'); I('BNE', 'bad'); I('INY'); I('CPY', '#112'); I('BNE', 'v1')
    I('LDX', '#4'); L('c1'); I('LDA', '$0300,x'); I('CMP', '#1'); I('BNE', 'bad'); I('DEX'); I('BPL', 'c1')
    I('LDX', '#5'); L('c2'); I('LDA', '$0310,x'); I('BNE', 'bad'); I('DEX'); I('BPL', 'c2')
    I('LDA', '$0316'); I('CMP', '#1'); I('BNE', 'bad')
    I('LDA', '#1'); I('STA', '$0321'); I('LDA', '#$2A'); I('JMP', 'show')
    L('bad'); I('LDA', '#2'); I('STA', '$0321'); I('LDA', '#$16')
    L('show'); I('PHA'); I('SEI'); I('LDA', '#0'); I('STA', '$2000'); I('LDA', '#$3F'); I('STA', '$2006'); I('LDA', '#0'); I('STA', '$2006'); I('PLA'); I('STA', '$2007')
    I('LDA', '#0'); I('STA', '$2006'); I('STA', '$2006'); I('LDA', '#$A5'); I('STA', '$0320'); I('LDA', '#$1E'); I('STA', '$2001'); L('end'); I('JMP', 'end')
    # ---- do_read: A = command, X = step.  Reads 12 bytes of the page the drive finds into $0400 + 16 * X ------------------------
    L('do_read'); I('STA', '$10'); I('STX', '$27'); I('TXA'); I('ASL'); I('ASL'); I('ASL'); I('ASL'); I('STA', '$23'); I('LDA', '#$04'); I('STA', '$24')
    I('LDA', '#0'); I('STA', '$30'); I('SEI'); I('LDA', '#$3C'); I('STA', '$4202'); I('JSR', 'sendcmd')
    L('wf'); I('LDA', '$4201'); I('AND', '#$40'); I('BNE', 'gotf'); I('LDA', '$30'); I('CMP', '#200'); I('BCC', 'wf')
    I('LDX', '$27'); I('LDA', '#1'); I('STA', '$0310,x'); I('RTS')
    L('gotf'); I('LDA', '#0'); I('STA', '$20'); I('STA', '$21'); I('STA', '$22'); I('LDA', '#$3E'); I('STA', '$4202'); I('CLI')
    L('wd'); I('LDA', '$22'); I('BNE', 'rdone'); I('LDA', '$30'); I('CMP', '#200'); I('BCC', 'wd')
    I('LDX', '$27'); I('LDA', '#2'); I('STA', '$0310,x')
    L('rdone'); I('SEI'); I('LDA', '#$3C'); I('STA', '$4202'); I('RTS')
    # ---- sendcmd: clock the byte in $10 out MSB first on $4202.7, clock = $4202.4, ready = $4202.6 ----------------------------
    L('sendcmd'); I('LDY', '#8')
    L('sb1'); I('ASL', '$10'); I('LDA', '#0'); I('ROR'); I('ORA', '#$3C'); I('STA', '$11'); I('STA', '$4202')
    L('w1'); I('LDA', '$4202'); I('AND', '#$40'); I('BEQ', 'w1')
    I('LDA', '$11'); I('AND', '#$EF'); I('STA', '$4202')
    L('w2'); I('LDA', '$4202'); I('AND', '#$40'); I('BNE', 'w2')
    I('DEY'); I('BNE', 'sb1'); I('LDA', '#$3C'); I('STA', '$4202')
    L('w3'); I('LDA', '$4202'); I('AND', '#$40'); I('BEQ', 'w3'); I('RTS')
    # ---- interrupts ---------------------------------------------------------------------------------
    L('nmi'); I('INC', '$30'); I('RTI')
    L('irq'); I('PHA'); I('TYA'); I('PHA'); I('LDA', '$20'); I('BNE', 'dat')
    I('LDA', '#1'); I('STA', '$20'); I('LDA', '#$3F'); I('STA', '$4202'); I('JMP', 'iout')       # 1st IRQ (end of lead-in): decoder on
    L('dat'); I('LDA', '$4200'); I('LDY', '$21'); I('STA', '($23),y'); I('INY'); I('STY', '$21')   # later IRQs: a byte is ready
    I('LDA', '#$3E'); I('STA', '$4202')                                                          # decoder off ...
    L('wb'); I('LDA', '$4201'); I('BMI', 'wb')                                                   # ... wait for $4201.7 to fall ...
    I('CPY', '#12'); I('BCS', 'fin'); I('LDA', '#$3F'); I('STA', '$4202'); I('JMP', 'iout')      # ... and on again
    L('fin'); I('LDA', '#$3C'); I('STA', '$4202'); I('LDA', '#1'); I('STA', '$22')
    L('iout'); I('PLA'); I('TAY'); I('PLA'); I('RTI')
    L('table'); a.out += expected()
    a.pad_to(0xFFFA); a.word('nmi'); a.word('reset'); a.word('irq')
    code = a.link()
    bank0 = bytearray(16384); bank0[0] = 0x80; bank0[0x10:0x10 + len(code)] = code[:0x4000 - 0x10]
    assert len(code) <= 0x4000 - 0x10 + 0, len(code)
    bios = bytearray()
    for b in range(16):
        if b == 0: bios += bank0
        else: blk = bytearray(16384); blk[0] = 0x80 + b; bios += blk
    return bytes(bios)

def build_wav():
    n = int(RATE * SEC); pcm = b''.join(struct.pack('<h', int(0.5 * 32767 * math.sin(2 * math.pi * 440 * i / RATE))) for i in range(n))
    return b'RIFF' + struct.pack('<I', 36 + len(pcm)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 1, RATE, RATE * 2, 2, 16) + b'data' + struct.pack('<I', len(pcm)) + pcm

def build_tape(audio_bytes, kind):
    out = b'STBX' + struct.pack('<II', 4, 0x100)
    for p in range(NPAGES):
        lead = int((0.5 + 0.5 * p) * RATE); data = lead + int(round(BITS_PER_LEAD * RATE / 4800.0))
        body = struct.pack('<II', lead, data) + page_bytes(p)
        out += b'PAGE' + struct.pack('<I', len(body)) + body
    out += b'AUDI' + struct.pack('<II', 4 + len(audio_bytes), kind) + audio_bytes
    return out

if __name__ == '__main__':
    od = sys.argv[1] if len(sys.argv) > 1 else '.'; os.makedirs(od, exist_ok=True)
    open(f'{od}/selftest_bios.bin', 'wb').write(build_bios())
    wav = build_wav(); open(f'{od}/selftest.wav', 'wb').write(wav)
    open(f'{od}/selftest.studybox', 'wb').write(build_tape(wav, 0))
    open(f'{od}/expected.txt', 'w').write(expected().hex())
    if '--ffmpeg' in sys.argv:
        for ext, kind, args in (('flac', 1, []), ('ogg', 2, ['-c:a', 'libvorbis']), ('mp3', 3, [])):
            f = f'{od}/selftest_audio.{ext}'
            subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', f'{od}/selftest.wav'] + args + [f], check=True)
            open(f'{od}/selftest_{ext}.studybox', 'wb').write(build_tape(open(f, 'rb').read(), kind))
    print('written to', od)
