#!/usr/bin/env python3
"""Generates deterministic NES test ROMs used to compare the C++ port against the original JavaScript core.
   kind 'fuzz'  : structured program, an LFSR picks hardware registers and values every frame (PPU, APU, mapper)
   kind 'code'  : random opcode stream (illegal opcodes included, JAMs replaced by NOP) behind a small prologue
"""
import random, struct, sys

# ---- minimal assembler ----------------------------------------------------------------------------
OPS = {}
def _t(name, **m):
    OPS[name] = m
_t('ADC', imm=0x69, zp=0x65, zpx=0x75, abs=0x6D, abx=0x7D, aby=0x79, inx=0x61, iny=0x71)
_t('AND', imm=0x29, zp=0x25, zpx=0x35, abs=0x2D, abx=0x3D, aby=0x39, inx=0x21, iny=0x31)
_t('ORA', imm=0x09, zp=0x05, zpx=0x15, abs=0x0D, abx=0x1D, aby=0x19, inx=0x01, iny=0x11)
_t('EOR', imm=0x49, zp=0x45, zpx=0x55, abs=0x4D, abx=0x5D, aby=0x59, inx=0x41, iny=0x51)
_t('CMP', imm=0xC9, zp=0xC5, zpx=0xD5, abs=0xCD, abx=0xDD, aby=0xD9, inx=0xC1, iny=0xD1)
_t('LDA', imm=0xA9, zp=0xA5, zpx=0xB5, abs=0xAD, abx=0xBD, aby=0xB9, inx=0xA1, iny=0xB1)
_t('STA', zp=0x85, zpx=0x95, abs=0x8D, abx=0x9D, aby=0x99, inx=0x81, iny=0x91)
_t('LDX', imm=0xA2, zp=0xA6, zpy=0xB6, abs=0xAE, aby=0xBE)
_t('LDY', imm=0xA0, zp=0xA4, zpx=0xB4, abs=0xAC, abx=0xBC)
_t('STX', zp=0x86, zpy=0x96, abs=0x8E)
_t('STY', zp=0x84, zpx=0x94, abs=0x8C)
_t('CPX', imm=0xE0, zp=0xE4, abs=0xEC)
_t('CPY', imm=0xC0, zp=0xC4, abs=0xCC)
_t('INC', zp=0xE6, zpx=0xF6, abs=0xEE, abx=0xFE)
_t('DEC', zp=0xC6, zpx=0xD6, abs=0xCE, abx=0xDE)
_t('ASL', acc=0x0A, zp=0x06, zpx=0x16, abs=0x0E, abx=0x1E)
_t('LSR', acc=0x4A, zp=0x46, zpx=0x56, abs=0x4E, abx=0x5E)
_t('ROL', acc=0x2A, zp=0x26, zpx=0x36, abs=0x2E, abx=0x3E)
_t('ROR', acc=0x6A, zp=0x66, zpx=0x76, abs=0x6E, abx=0x7E)
_t('BIT', zp=0x24, abs=0x2C)
_t('JMP', abs=0x4C, ind=0x6C)
_t('JSR', abs=0x20)
for n, o in dict(BPL=0x10, BMI=0x30, BVC=0x50, BVS=0x70, BCC=0x90, BCS=0xB0, BNE=0xD0, BEQ=0xF0).items():
    _t(n, rel=o)
for n, o in dict(RTS=0x60, RTI=0x40, PHA=0x48, PLA=0x68, PHP=0x08, PLP=0x28, SEI=0x78, CLI=0x58, CLC=0x18, SEC=0x38,
                 CLD=0xD8, SED=0xF8, CLV=0xB8, TAX=0xAA, TXA=0x8A, TAY=0xA8, TYA=0x98, TSX=0xBA, TXS=0x9A,
                 INX=0xE8, INY=0xC8, DEX=0xCA, DEY=0x88, NOP=0xEA, BRK=0x00).items():
    _t(n, imp=o)

class Asm:
    def __init__(self, org):
        self.org = org; self.out = bytearray(); self.labels = {}; self.fix = []
    @property
    def pc(self): return self.org + len(self.out)
    def label(self, n): self.labels[n] = self.pc
    def byte(self, *b): self.out += bytes(x & 255 for x in b)
    def word(self, w):
        if isinstance(w, str): self.fix.append((len(self.out), w, 'abs')); self.out += b'\0\0'
        else: self.out += struct.pack('<H', w)
    def pad_to(self, addr):
        assert self.pc <= addr, (hex(self.pc), hex(addr)); self.out += bytes(addr - self.pc)
    def ins(self, mn, arg=None):
        m = OPS[mn]
        if arg is None:
            mode = 'imp' if 'imp' in m else 'acc'; self.out.append(m[mode]); return
        if isinstance(arg, str) and arg.startswith('#'):
            self.out.append(m['imm']); self.byte(self._v(arg[1:])); return
        if 'rel' in m:
            self.out.append(m['rel']); self.fix.append((len(self.out), arg, 'rel')); self.out.append(0); return
        s = arg if isinstance(arg, str) else None
        if s and s.startswith('('):
            if s.endswith(',x)'): self.out.append(m['inx']); self.byte(self._v(s[1:-3])); return
            if s.endswith('),y'): self.out.append(m['iny']); self.byte(self._v(s[1:-3])); return
            self.out.append(m['ind']); self.word(self._wv(s[1:-1])); return
        idx = ''
        if s and s.endswith(',x'): idx = 'x'; s = s[:-2]
        elif s and s.endswith(',y'): idx = 'y'; s = s[:-2]
        v = self._wv(s if s is not None else arg)
        zp = isinstance(v, int) and v < 256 and (('zp' + idx) in m)
        if zp: self.out.append(m['zp' + idx]); self.byte(v)
        else:
            self.out.append(m['ab' + ('s' if not idx else idx)] if idx == '' else m['ab' + idx]); self.word(v)
    def _v(self, x):
        if isinstance(x, int): return x
        x = x.strip()
        if x.startswith('$'): return int(x[1:], 16)
        if x.startswith('<'): return ('lo', x[1:])
        return int(x, 0)
    def _wv(self, x):
        if isinstance(x, int): return x
        x = x.strip()
        if x.startswith('$'): return int(x[1:], 16)
        if x.isdigit(): return int(x)
        return x  # label
    def link(self):
        for pos, name, kind in self.fix:
            t = self.labels[name]
            if kind == 'abs': self.out[pos:pos + 2] = struct.pack('<H', t)
            else:
                d = t - (self.org + pos + 1)
                assert -128 <= d <= 127, (name, d); self.out[pos] = d & 255
        return bytes(self.out)

# ---- register tables per mapper ------------------------------------------------------------------
COMMON = [0x2000, 0x2001, 0x2001, 0x2003, 0x2004, 0x2005, 0x2005, 0x2006, 0x2006, 0x2007, 0x2007, 0x2000, 0x2005, 0x2006,
          0x4000, 0x4001, 0x4002, 0x4003, 0x4004, 0x4005, 0x4006, 0x4007, 0x4008, 0x400A, 0x400B, 0x400C, 0x400E, 0x400F,
          0x4010, 0x4011, 0x4012, 0x4013, 0x4015, 0x4015, 0x4017, 0x4014, 0x4016]
MAP = {
    0: [], 3: [0x8000, 0x8000], 2: [0x8000, 0x8000],
    1: [0x8000, 0x8000, 0xA000, 0xC000, 0xE000, 0x9FFF, 0xBFFF, 0xDFFF, 0xFFFF],
    4: [0x8000, 0x8001, 0x8001, 0x8001, 0xA000, 0xA001, 0xC000, 0xC001, 0xE000, 0xE001, 0x8000, 0x8001, 0x6000],
    5: [0x5100, 0x5101, 0x5102, 0x5103, 0x5104, 0x5105, 0x5106, 0x5107, 0x5113, 0x5114, 0x5115, 0x5116, 0x5117,
        0x5120, 0x5121, 0x5122, 0x5123, 0x5124, 0x5125, 0x5126, 0x5127, 0x5128, 0x5129, 0x512A, 0x512B, 0x5130,
        0x5200, 0x5201, 0x5202, 0x5203, 0x5204, 0x5205, 0x5206, 0x5000, 0x5001, 0x5002, 0x5003, 0x5004, 0x5005,
        0x5006, 0x5007, 0x5010, 0x5011, 0x5015, 0x5C00, 0x5C10, 0x5C20, 0x6000, 0x8000, 0xA000],
    63: [0x8000, 0x8001, 0x8002, 0x8004, 0x8008, 0x8010, 0x8020, 0x8040, 0x8100, 0x8200, 0x8300, 0x8400, 0x8800, 0x8C03, 0x9FFF, 0xA123, 0xC456, 0xE789],
    90: [0x8000, 0x8001, 0x8002, 0x8003, 0x9000, 0x9001, 0x9002, 0x9003, 0x9004, 0x9005, 0x9006, 0x9007, 0xA000, 0xA001, 0xA002, 0xA003,
         0xA004, 0xA005, 0xA006, 0xA007, 0xB000, 0xB001, 0xC000, 0xC001, 0xC002, 0xC003, 0xC004, 0xC005, 0xC006, 0xD000, 0xD001, 0xD002, 0xD003,
         0x5800, 0x5801, 0x5803],
}
IRQ_ACK = {4: ('sta', 0xE000), 5: ('lda', 0x5204), 90: ('sta', 0xC002), 0: ('lda', 0x4015)}

def build_fuzz(mapper, rnd, k_writes=6):
    tbl = list(COMMON) + MAP.get(mapper, [])
    # table size must be a power of two for the AND mask: repeat entries
    n = 1
    while n < len(tbl): n *= 2
    while len(tbl) < n: tbl.append(rnd.choice(tbl))
    a = Asm(0xF800)
    # reset ----------------------------------------------------------------------------------------
    a.label('reset')
    a.ins('SEI'); a.ins('CLD'); a.ins('LDX', '#$FF'); a.ins('TXS')
    a.ins('LDA', '#0'); a.ins('STA', '$2000'); a.ins('STA', '$2001')
    a.ins('BIT', '$2002')
    a.label('w1'); a.ins('BIT', '$2002'); a.ins('BPL', 'w1')
    a.ins('LDA', '#1'); a.ins('STA', '$00'); a.ins('LDA', '#$A5'); a.ins('STA', '$01')   # lfsr seed
    # palette
    a.ins('LDA', '#$3F'); a.ins('STA', '$2006'); a.ins('LDA', '#0'); a.ins('STA', '$2006')
    a.ins('LDX', '#0')
    a.label('pl'); a.ins('LDA', 'paltab,x'); a.ins('STA', '$2007'); a.ins('INX'); a.ins('CPX', '#32'); a.ins('BNE', 'pl')
    # nametable fill: 2 KB with a hashed pattern (also exercises attribute tables)
    a.ins('LDA', '#$20'); a.ins('STA', '$2006'); a.ins('LDA', '#0'); a.ins('STA', '$2006')
    a.ins('LDX', '#0'); a.ins('LDY', '#8')
    a.label('nt'); a.ins('TXA'); a.ins('ASL'); a.ins('EOR', '$00'); a.ins('STA', '$2007'); a.ins('INX'); a.ins('BNE', 'nt')
    a.ins('INC', '$01'); a.ins('DEY'); a.ins('BNE', 'nt')
    # oam page in RAM $0200 random-ish
    a.ins('LDX', '#0')
    a.label('oa'); a.ins('TXA'); a.ins('ASL'); a.ins('EOR', '#$5B'); a.ins('STA', '$0200,x'); a.ins('INX'); a.ins('BNE', 'oa')
    a.ins('LDA', '#2'); a.ins('STA', '$4014')
    # apu on
    a.ins('LDA', '#$0F'); a.ins('STA', '$4015')
    a.ins('LDA', '#$9F'); a.ins('STA', '$4000'); a.ins('LDA', '#$3F'); a.ins('STA', '$4001')
    a.ins('LDA', '#$70'); a.ins('STA', '$4002'); a.ins('LDA', '#$18'); a.ins('STA', '$4003')
    a.ins('LDA', '#$4F'); a.ins('STA', '$4004'); a.ins('LDA', '#$C0'); a.ins('STA', '$4008'); a.ins('LDA', '#$55'); a.ins('STA', '$400A'); a.ins('LDA', '#$20'); a.ins('STA', '$400B')
    a.ins('LDA', '#$3F'); a.ins('STA', '$400C'); a.ins('LDA', '#$05'); a.ins('STA', '$400E'); a.ins('LDA', '#$08'); a.ins('STA', '$400F')
    a.ins('LDA', '#$4E'); a.ins('STA', '$4010'); a.ins('LDA', '#$10'); a.ins('STA', '$4012'); a.ins('LDA', '#$20'); a.ins('STA', '$4013')
    a.ins('LDA', '#$1F'); a.ins('STA', '$4015')
    a.ins('LDA', '#$90'); a.ins('STA', '$2000'); a.ins('LDA', '#$1E'); a.ins('STA', '$2001')
    a.ins('CLI')
    # main loop: poll status regs in odd ways, until NMI interrupts
    a.label('main')
    a.ins('LDA', '$2002'); a.ins('AND', '#$C0'); a.ins('EOR', '$0300'); a.ins('STA', '$0300')
    a.ins('LDA', '$4015'); a.ins('EOR', '$0301'); a.ins('STA', '$0301')
    a.ins('LDA', '$4016'); a.ins('LDA', '$4017'); a.ins('LDA', '$2004'); a.ins('LDA', '$2007')
    a.ins('INC', '$0302'); a.ins('JMP', 'main')
    # rnd: 16 bit galois lfsr, A = low byte
    a.label('rnd')
    a.ins('LSR', '$01'); a.ins('ROR', '$00'); a.ins('BCC', 'rn1'); a.ins('LDA', '$01'); a.ins('EOR', '#$B4'); a.ins('STA', '$01')
    a.label('rn1'); a.ins('LDA', '$00'); a.ins('RTS')
    # table data
    a.label('paltab')
    for i in range(32): a.byte(rnd.randrange(64))
    a.label('tbl')
    for t in tbl: a.word(t)
    a.pad_to(0xFB00)
    # NMI ------------------------------------------------------------------------------------------
    a.label('nmi')
    a.ins('PHA'); a.ins('TXA'); a.ins('PHA'); a.ins('TYA'); a.ins('PHA')
    a.ins('INC', '$02')
    a.ins('LDY', '#%d' % k_writes)
    a.label('nl')
    a.ins('JSR', 'rnd'); a.ins('AND', '#%d' % (n - 1)); a.ins('ASL'); a.ins('TAX')
    a.ins('LDA', 'tbl,x'); a.ins('STA', '$03'); a.ins('LDA', 'tbl+1,x') if False else None
    a.ins('INX'); a.ins('LDA', 'tbl,x'); a.ins('STA', '$04')
    a.ins('JSR', 'rnd'); a.ins('LDX', '#0'); a.ins('STA', '($03,x)')
    a.ins('DEY'); a.ins('BNE', 'nl')
    # keep the show going most of the time: restore sane PPU state depending on lfsr bits
    a.ins('LDA', '$00'); a.ins('AND', '#7'); a.ins('BNE', 'nsk')
    a.ins('LDA', '#$90'); a.ins('ORA', '$00'); a.ins('AND', '#$B9'); a.ins('ORA', '#$80'); a.ins('STA', '$2000')
    a.ins('LDA', '$01'); a.ins('ORA', '#$18'); a.ins('STA', '$2001')
    a.label('nsk')
    a.ins('LDA', '$02'); a.ins('AND', '#3'); a.ins('BNE', 'nsc')
    a.ins('LDA', '$02'); a.ins('STA', '$2005'); a.ins('LDA', '$00'); a.ins('STA', '$2005')
    a.label('nsc')
    a.ins('PLA'); a.ins('TAY'); a.ins('PLA'); a.ins('TAX'); a.ins('PLA'); a.ins('RTI')
    a.pad_to(0xFC00)
    # IRQ ------------------------------------------------------------------------------------------
    a.label('irq')
    a.ins('PHA')
    op, ad = IRQ_ACK.get(mapper, ('lda', 0x4015))
    a.ins(op.upper(), '$%04X' % ad)
    a.ins('LDA', '$4015'); a.ins('INC', '$0303')
    a.ins('PLA'); a.ins('RTI')
    a.pad_to(0xFFFA)
    a.word('nmi'); a.word('reset'); a.word('irq')
    return a.link()

def build_code(mapper, rnd):
    """prologue sets a sane picture; NMI and IRQ then keep restarting execution at a random address with random registers"""
    a = Asm(0xF800)
    a.label('reset')
    a.ins('SEI'); a.ins('CLD'); a.ins('LDX', '#$FF'); a.ins('TXS')
    a.ins('LDA', '#1'); a.ins('STA', '$00'); a.ins('LDA', '#$A5'); a.ins('STA', '$01')
    a.ins('LDA', '#0'); a.ins('STA', '$2000'); a.ins('STA', '$2001'); a.ins('BIT', '$2002')
    a.label('w1'); a.ins('BIT', '$2002'); a.ins('BPL', 'w1')
    a.ins('LDA', '#$3F'); a.ins('STA', '$2006'); a.ins('LDA', '#0'); a.ins('STA', '$2006'); a.ins('LDX', '#0')
    a.label('pl'); a.ins('LDA', 'paltab,x'); a.ins('STA', '$2007'); a.ins('INX'); a.ins('CPX', '#32'); a.ins('BNE', 'pl')
    a.ins('LDA', '#$20'); a.ins('STA', '$2006'); a.ins('LDA', '#0'); a.ins('STA', '$2006'); a.ins('LDX', '#0'); a.ins('LDY', '#8')
    a.label('nt'); a.ins('TXA'); a.ins('ASL'); a.ins('STA', '$2007'); a.ins('INX'); a.ins('BNE', 'nt'); a.ins('DEY'); a.ins('BNE', 'nt')
    a.ins('LDA', '#$0F'); a.ins('STA', '$4015'); a.ins('LDA', '#$90'); a.ins('STA', '$2000'); a.ins('LDA', '#$1E'); a.ins('STA', '$2001')
    a.ins('CLI'); a.label('spin'); a.ins('JMP', 'spin')
    a.label('rnd')
    a.ins('LSR', '$01'); a.ins('ROR', '$00'); a.ins('BCC', 'rn1'); a.ins('LDA', '$01'); a.ins('EOR', '#$B4'); a.ins('STA', '$01')
    a.label('rn1'); a.ins('LDA', '$00'); a.ins('RTS')
    a.label('paltab')
    for i in range(32): a.byte(rnd.randrange(64))
    a.pad_to(0xFB00)
    a.label('nmi')
    a.ins('LDX', '#$FF'); a.ins('TXS')
    a.ins('JSR', 'rnd'); a.ins('STA', '$10')
    a.ins('JSR', 'rnd'); a.ins('AND', '#$7F'); a.ins('ORA', '#$80'); a.ins('STA', '$11')
    a.ins('LDA', '#0'); a.ins('STA', '$4017'); a.ins('LDA', '#$90'); a.ins('STA', '$2000')
    a.ins('JSR', 'rnd'); a.ins('AND', '#$FB'); a.ins('PHA'); a.ins('PLP')
    a.ins('JSR', 'rnd'); a.ins('TAX'); a.ins('JSR', 'rnd'); a.ins('TAY'); a.ins('JSR', 'rnd')
    a.ins('JMP', '($0010)')
    a.pad_to(0xFC00)
    a.label('irq'); a.ins('LDA', '$4015'); a.ins('JMP', 'nmi')
    a.pad_to(0xFFFA); a.word('nmi'); a.word('reset'); a.word('irq')
    return a.link()

def sane_random_bytes(rnd, n):
    jam = {0x02, 0x12, 0x22, 0x32, 0x42, 0x52, 0x62, 0x72, 0x92, 0xB2, 0xD2, 0xF2}
    # favour classic loads/stores/branches so programs do something useful
    out = bytearray()
    while len(out) < n:
        b = rnd.randrange(256)
        if b in jam: b = 0xEA
        out.append(b)
    return out

def make_rom(mapper, kind, seed, prg16=8, chr8=8, vertical=None, battery=False, nes2=None):
    rnd = random.Random(seed)
    if mapper in (0,): prg16 = min(prg16, 2)
    if mapper == 3: prg16 = 2
    prg = bytearray(sane_random_bytes(rnd, prg16 * 16384)) if kind == 'code' else bytearray(rnd.randrange(256) for _ in range(prg16 * 16384))
    tail = build_fuzz(mapper, rnd) if kind == 'fuzz' else build_code(mapper, rnd)
    # the program lives at $F800-$FFFF; put the same 2 KB tail at the end of every 8 KB page
    for pg in range(prg16 * 2):
        base = pg * 8192 + 0x1800
        prg[base:base + 2048] = tail[:2048]
    if mapper in (0, 3) and prg16 == 1:
        pass
    chr_ = bytes(rnd.randrange(256) for _ in range(chr8 * 8192))
    flags6 = ((mapper & 15) << 4) | (rnd.randrange(2) if vertical is None else vertical) | (2 if battery else 0)
    flags7 = mapper & 0xF0
    hdr = bytearray(b'NES\x1a' + bytes([prg16, chr8, flags6, flags7]) + bytes(8))
    if mapper == 63: hdr[5] = 0
    return bytes(hdr) + bytes(prg) + (b'' if mapper == 63 else chr_)

CONFIGS = {  # name -> (mapper, prg16, chr8)
    'nrom': (0, 2, 1), 'nromram': (0, 2, 0), 'mmc1': (1, 8, 8), 'mmc1s': (1, 32, 0), 'uxrom': (2, 8, 0), 'cnrom': (3, 2, 4),
    'mmc3': (4, 8, 16), 'mmc5': (5, 8, 16), 'ntdec': (63, 8, 0), 'jy': (90, 8, 16),
}

if __name__ == '__main__':
    kind, name, seed, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    m, p, c = CONFIGS[name]
    open(out, 'wb').write(make_rom(m, kind, seed, p, c))
