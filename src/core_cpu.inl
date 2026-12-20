// Included by nes_core.cpp. CPU bus, DMA and instruction execution, ported from FlipNES v1.95.
// NOTE: every compound expression that performs several bus reads is split so reads happen in the JavaScript order.
namespace nes {

static inline int inp() { if (tas && tas->on) return tas->cur; if (hooks.input) hooks.input(); return keys; }
static inline int inp2() { if (tas && tas->on) { if (!tas->live2) return tas->cur2; if (hooks.input) hooks.input(); return tas->cur2 | keys2; } if (hooks.input) hooks.input(); return keys2; }

// Vs. System ports: stick 1 on $4016 (or $4017 when swapped), coin / service / DIP bits share the same bytes (NESdev "Vs. System").
static inline int vsPad(int v) { return vsSwapSS ? (v & ~12) | ((v & 4) << 1) | ((v & 8) >> 1) : v; }
static inline int vsIn(int p) { return vsPad(((p == 0) != vsSwap) ? inp() : inp2()); }
static int vsRd(int a) {
    if (a == 0x4016) {
        if (strobe) latch = vsIn(0); int b = latch & 1; if (!strobe) latch = latch >> 1 | 128;
        return b | (vsSvc ? 4 : 0) | (vsDipV & 3) << 3 | (vsCoinT[0] > 0 ? 0x20 : 0) | (vsCoinT[1] > 0 ? 0x40 : 0);
    }
    if (strobe) latch2 = vsIn(1); int b = latch2 & 1; if (!strobe) latch2 = latch2 >> 1 | 128;
    return b | (vsDipV & 0xfc);
}

static void bt(int r, int a) { atick(); tkd++; if (r && dmcReq) dmcDma(a); }
static int rd(int a) { if (inS) bt(1, a); return ibus = rd1(a); }
static void wr(int a, int d) { if (inS) bt(0, 0); ibus = d; wr1(a, d); }

static void dmcImplicit() { if (D.len == 1 && !D.loop && D.bits == 1 && D.tm == 0 && D.buf >= 0) { D.shift = D.buf; D.sil = 0; D.ca = D.addr; D.cl = D.len; D.disAt = cyc + impK; } }
static void dmcGet() { D.buf = rd1(D.ca); D.ca = ((D.ca + 1) & 0xffff) | 0x8000; D.cl--; if (!D.cl) { if (D.loop) { D.ca = D.addr; D.cl = D.len; } else if (D.ie) D.irq = 1; } dmaN++; }
static void oamDmaRun() {
    int sc = 0, oh = 1, oOn = 1, dRun = 0, dH = 0, dD = 0; dmaOn = 1;
    while (oOn || dRun) {
        atick(); tkd++;
        if (dmcReq) { dmcReq = 0; if (D.buf < 0 && D.cl > 0 && !dRun) { dRun = 1; dH = 1; dD = 1; } }
        if (oh) oh = 0;
        else if (cyc & 1) { if (dRun && !dH && !dD) { dmcGet(); dRun = 0; dmcImplicit(); } else if (oOn && !(sc & 1)) sc++; }
        else if (oOn && (sc & 1)) { sc++; if (sc == 512) oOn = 0; }
        if (dH) dH = 0; else if (dD) dD = 0;
    }
    dmaOn = 0; if (D.dsb) { D.cl = 0; D.dsb = 0; }
}
static int dmcFetch(int a) {
    int vv = rd1(D.ca);
    if (a >= 0x4000 && a < 0x4020) { int lo = D.ca & 31; if (lo >= 0x15 && lo <= 0x17) { bus = vv; x5 = 1; rd1(0x4000 | lo); x5 = 0; } }
    return vv;
}
static void dmcDma(int a) {
    dmcReq = 0; if (D.buf >= 0 || D.cl <= 0) return;
    if (D.disAt && cyc >= D.disAt - 2) { atick(); tkd++; dmaCy++; D.disAt = 0; D.dsb = 0; D.cl = 0; return; }
    dmaOn = 1;
    int n = inOam ? 2 : (cyc & 1) ? 3 : 4; bool hr = !inOam && ((a >= 0x2000 && a < 0x4000) || a == 0x4015), pad = !inOam && (a == 0x4016 || a == 0x4017);
    if (hr || pad) rd1(a);
    for (int i = 1; i < n; i++) { atick(); tkd++; if (hr && i < n - 1) rd1(a); }
    int fv = dmcFetch(a); D.ca = ((D.ca + 1) & 0xffff) | 0x8000; D.cl--; if (!D.cl) { if (D.loop) { D.ca = D.addr; D.cl = D.len; } else if (D.ie) D.irq = 1; }
    atick(); tkd++; dmaCy += n; dmaN++; dmcReq = 0; D.buf = fv; dmaOn = 0;
    if (D.dsb) { D.cl = 0; D.dsb = 0; } else dmcImplicit();
}
static int rd1(int a) {
    int vv = rd0(a);
    if (chtN && a >= 0x8000) { int i = a - 0x8000, c = chtV[i]; if (c >= 0 && (chtC[i] < 0 || chtC[i] == vv)) vv = c; }
    if (a != 0x4015) bus = vv;
    return vv;
}
static int rd0(int a) {
    if (a < 0x2000) return ram[a & 0x7ff];
    if (nsfDrv && ((a >> 8) == 0x54 || a >= 0xFFFA)) return animDrvRd(a);   // .nesanim: the NSF driver
    if (gm && a >= 0x4020) return gRd(a);
    if (mapper == 20 && a >= 0x4020) return fdsRd(a);
    if (mapper == 186 && a >= 0x4200) return sbRd(a);
    if (mapper == 5 && a >= 0x5000) return m5Rd(a);
    if (a >= 0x8000 && mapper == 63) { int o = m63p[a >> 13 & 3]; if (o < 0) { m63ob++; return bus; } return PRG(o + (a & 0x1fff)); }
    if (a >= 0x8000 && mapper == 90) return PRG(jyP[a >> 13 & 3] + (a & 0x1fff));
    if (a >= 0x8000) {
        int n = (int)prg.size(); if (!n) return 0;
        return PRG(mapper == 4 ? mmcPrg(a) : mapper == 1 ? m1prg(a) : mapper == 2 ? (a < 0xC000 ? prgB * 16384 + (a & 0x3fff) : n - 16384 + (a & 0x3fff)) : (a & 0x7fff) % n);
    }
    if (a < 0x4000) return ppuR(a & 7);
    if (a == 0x4016 && vsOn) return vsRd(a);
    if (a == 0x4016) { if (strobe) latch = inp(); int b = latch & 1; if (!strobe) latch = latch >> 1 | 128; return (bus & 0xe0) | b; }
    if (a == 0x4015) {
        int vv = (P[0].len > 0) | (P[1].len > 0) << 1 | (T.len > 0) << 2 | (N.len > 0) << 3 | (D.cl > 0) << 4 | ((x5 ? bus : ibus) & 32) | (fIrq ? 64 : 0) | (D.irq ? 128 : 0);
        if (fIrq) { fAck = 1; fClr = 1; }
        return vv;
    }
    if (mapper == 90 && a >= 0x5000 && a < 0x8000) { int r = jyLow(a); if (r >= 0) return r; }
    if (a >= 0x6000 && hasRam) return (size_t)(a - 0x6000) < sram.size() ? sram[a - 0x6000] : 0;
    if (a == 0x4017 && vsOn) return vsRd(a);
    if (a == 0x4017) { if (strobe) latch2 = inp2(); int b = latch2 & 1; if (!strobe) latch2 = latch2 >> 1 | 128; return (bus & 0xe0) | b; }
    return bus;
}
static void wr1(int a, int d) {
    bus = d; if (a == 0x4014 || a >= 0x4020) ppuSync(); if (jyWr) jyClk();
    if (a < 0x2000) ram[a & 0x7ff] = (u8)d;
    else if (a < 0x4000) ppuW(a & 7, d);
    else if (a == 0x4014) {
        bool rm2 = cyc - lastD4014 <= 1; lastD4014 = cyc; int b = d << 8; bool act = pc >= 0x4000 && pc < 0x4020;
        for (int i = 0; i < 256; i++) {
            int sa = b + i, lo = sa & 31, vv;
            if (act && lo >= 0x15 && lo <= 0x17) { bus = (sa >= 0x4000 && sa < 0x4020) ? bus : rd1(sa); x5 = 1; vv = rd1(0x4000 | lo); x5 = 0; }
            else vv = (sa >= 0x4000 && sa < 0x4020) ? bus : rd1(sa);
            oam[(oa + i) & 255] = (u8)vv; bus = vv; if (fClr) { fClr = 0; fIrq = 0; }
        }
        pset(bus, 255); if (!rm2) stall++;
    }
    else if (a == 0x4016) { if (d & 1) { if (!strobe) tHi = cyc; strobe = 1; } else { if (strobe && (cyc - tHi > 1 || !(cyc & 1))) { if (vsOn) { latch = vsIn(0); latch2 = vsIn(1); } else { latch = inp(); latch2 = inp2(); } } strobe = 0; } if (epOn) epUni(d); if (vsOn) vsW4016(d); }
    else if (a < 0x4018) apuW(a, d);
    else if (a >= 0x401c && a < 0x4020) { if (epMode != 2) { if (!epOn) { epSeen = 1; epUpd(); char b[80]; snprintf(b, sizeof b, "EPSM audio detected (write to $%X)", a); msg(b); } epPort(a & 3, d); } }
    else if (gm) gWr(a, d);
    else if (mapper == 5 && a >= 0x5000) m5Wr(a, d);
    else if (mapper == 20) fdsWr(a, d);
    else if (mapper == 186) sbWr(a, d);
    else if (a >= 0x5000 && a < 0x6000) { if (mapper == 90) jyW5(a, d); }
    else if (a >= 0x8000) {
        if (mapper == 90) jyW(a, d); else if (mapper == 4) mmcW(a, d); else if (mapper == 1) m1w(a, d);
        else if (mapper == 2) { int n = (int)(prg.size() >> 14); prgB = n ? d % n : 0; }
        else if (mapper == 3) { int n = (int)(chr.size() >> 13); chrB = n ? d % n : 0; }
        else if (mapper == 63) m63w(a);
    }
    else if (a >= 0x6000 && hasRam) { if ((size_t)(a - 0x6000) < sram.size()) sram[a - 0x6000] = (u8)d; }
}

// ---- 6502 -----------------------------------------------------------------------------------------------
static inline void nz(int x) { p = (p & 0x7d) | (x & 128) | (x ? 0 : 2); }
static int fp() { int vv = rd(pc); pc = pc + 1 & 0xffff; return vv; }
static void push(int x) { wr(0x100 + sp, x); sp = sp - 1 & 255; }
static int pull() { sp = sp + 1 & 255; return rd(0x100 + sp); }
static void adc(int x) { int s = A + x + (p & 1); p = (p & 0x3c) | (s > 255 ? 1 : 0) | ((~(A ^ x) & (A ^ s) & 128) ? 64 : 0); A = s & 255; nz(A); }
static void cmp(int r, int x) { p = (p & 0x7c) | (r >= x ? 1 : 0); nz((r - x) & 255); }
static int sh(int k, int x) {
    int c, r;
    if (k == 0) { c = x >> 7; r = x << 1 & 255; } else if (k == 1) { c = x >> 7; r = (x << 1 | (p & 1)) & 255; }
    else if (k == 2) { c = x & 1; r = x >> 1; } else { c = x & 1; r = x >> 1 | (p & 1) << 7; }
    p = (p & 254) | c; nz(r); return r;
}
static int rd16(int a) { int lo = rd(a); int hi = rd((a + 1) & 0xffff); return lo | hi << 8; }
static int ea(int m) {
    int a, b;
    switch (m) {
        case 0: { int q = pc; pc = pc + 1 & 0xffff; return q; }
        case 1: return fp();
        case 2: b = fp(); rd(b); return (b + X) & 255;
        case 8: b = fp(); rd(b); return (b + Y) & 255;
        case 3: a = rd16(pc); pc = pc + 2 & 0xffff; return a;
        case 4: case 5: a = rd16(pc); pc = pc + 2 & 0xffff; b = a + (m == 4 ? X : Y); cr = ((a ^ b) & 0xff00) ? 1 : 0; if (cr || dmy) rd((a & 0xff00) | (b & 255)); return b & 0xffff;
        case 6: { b = fp(); rd(b); b = (b + X) & 255; int lo = rd(b); int hi = rd((b + 1) & 255); return lo | hi << 8; }
        default: { b = fp(); int lo = rd(b); int hi = rd((b + 1) & 255); a = lo | hi << 8; int c = a + Y; cr = ((a ^ c) & 0xff00) ? 1 : 0; if (cr || dmy) rd((a & 0xff00) | (c & 255)); return c & 0xffff; }
    }
}
static int mc(int m, int rmw, int st) {
    static const int base[9] = {2, 3, 4, 4, 4, 4, 6, 5, 4}; int e = 0;
    if (m == 4 || m == 5 || m == 7) e = (rmw || st) ? 1 : cr;
    return base[m] + e + (rmw ? 2 : 0);
}
static int ab() { int q = rd16(pc); pc = pc + 2 & 0xffff; return q; }
static void shx(int bs, int i, int val, int) {
    int e = bs + i, d0 = dmaN; rd((bs & 0xff00) | (e & 255));
    int vv = (dmaN != d0 ? val : (val & ((bs >> 8) + 1))) & 255;
    wr(((bs ^ e) & 0xff00) ? ((e & 255) | vv << 8) : (e & 0xffff), vv);
}
static void intClr() { icN = icI = 0; noInt = 0; iPoll = p & 4; }
static int doInt(int brk, int isN) {
    if (!brk) rd(pc);
    rd(pc); if (brk) pc = pc + 1 & 0xffff;
    push(pc >> 8); push(pc & 255);
    int useN = isN || nmi; nmi = 0;
    push(brk ? (p | 48) : ((p & ~16) | 32));
    p |= 4;
    int a = useN ? 0xfffa : 0xfffe;
    pc = rd16(a);
    noInt = 1; iPoll = 4; return 7;
}
static int exec();
static int step() {
    stepN++;
    if (noInt) noInt = 0;
    else { if (icN) return doInt(0, 1); if (icI && !iPoll) return doInt(0, 0); }
    int iOld = p & 4, cy = exec();
    iPoll = (lastOp == 0x58 || lastOp == 0x78 || lastOp == 0x28) ? iOld : (p & 4);
    return cy;
}
static u8 IMPL[256];
static int exec() {
    int o = fp(), c = o & 3, b = o >> 2 & 7, aa = o >> 5, m, ad, r, k; lastOp = o;
    if (IMPL[o]) rd(pc);
    if ((o & 31) == 16) {
        static const int fl[4] = {128, 64, 1, 2}; int f = fl[o >> 6]; bool tk = ((p & f) != 0) == !!(o & 32); int n = fp();
        if (!tk) return 2;
        int sN = icN, sI = icI;
        n = (int8_t)n; int np = pc + n & 0xffff; k = ((np ^ pc) & 0xff00) ? 4 : 3; rd(pc); if (k == 3) { icN = sN; icI = sI; } if (k == 4) rd((pc & 0xff00) | (np & 255)); pc = np & 0xffff; return k;
    }
    switch (o) {
        case 0x00: return doInt(1, 0);
        case 0x20: ad = fp(); rd(0x100 + sp); push(pc >> 8); push(pc & 255); pc = ad | rd(pc) << 8; return 6;
        case 0x40: rd(pc); rd(0x100 + sp); p = (pull() & ~16) | 32; { int lo = pull(); int hi = pull(); pc = lo | hi << 8; } return 6;
        case 0x60: { rd(pc); int lo = pull(); int hi = pull(); ad = lo | hi << 8; rd(ad); pc = (ad + 1) & 0xffff; return 6; }
        case 0x08: rd(pc); push(p | 48); return 3;
        case 0x28: rd(pc); rd(0x100 + sp); p = (pull() & ~16) | 32; return 4;
        case 0x48: rd(pc); push(A); return 3;
        case 0x68: rd(pc); rd(0x100 + sp); A = pull(); nz(A); return 4;
        case 0x88: Y = Y - 1 & 255; nz(Y); return 2;
        case 0xa8: Y = A; nz(Y); return 2;
        case 0xc8: Y = Y + 1 & 255; nz(Y); return 2;
        case 0xe8: X = X + 1 & 255; nz(X); return 2;
        case 0x18: p &= ~1; return 2;
        case 0x38: p |= 1; return 2;
        case 0x58: p &= ~4; return 2;
        case 0x78: p |= 4; return 2;
        case 0x98: A = Y; nz(A); return 2;
        case 0xb8: p &= ~64; return 2;
        case 0xd8: p &= ~8; return 2;
        case 0xf8: p |= 8; return 2;
        case 0x8a: A = X; nz(A); return 2;
        case 0xaa: X = A; nz(X); return 2;
        case 0xca: X = X - 1 & 255; nz(X); return 2;
        case 0xea: return 2;
        case 0x9a: sp = X; return 2;
        case 0xba: X = sp; nz(X); return 2;
        case 0x4c: pc = rd16(pc); return 3;
        case 0x6c: { ad = rd16(pc); int lo = rd(ad); int hi = rd((ad & 0xff00) | ((ad + 1) & 255)); pc = lo | hi << 8; return 5; }
        case 0x02: case 0x12: case 0x22: case 0x32: case 0x42: case 0x52: case 0x62: case 0x72: case 0x92: case 0xb2: case 0xd2: case 0xf2: pc = pc - 1 & 0xffff; return 2;
        case 0x80: case 0x82: case 0x89: case 0xc2: case 0xe2: fp(); return 2;
        case 0x9c: ad = ab(); shx(ad, X, Y, 5); return 5;
        case 0x9e: ad = ab(); shx(ad, Y, X, 5); return 5;
        case 0x9f: ad = ab(); shx(ad, Y, A & X, 5); return 5;
        case 0x9b: ad = ab(); sp = A & X; shx(ad, Y, sp, 5); return 5;
        case 0x93: { k = fp(); int lo = rd(k); int hi = rd((k + 1) & 255); ad = lo | hi << 8; shx(ad, Y, A & X, 6); return 6; }
        case 0xbb: ad = ab(); r = rd((ad + Y) & 0xffff) & sp; A = X = sp = r; nz(A); return 4 + (((ad ^ (ad + Y)) & 0xff00) ? 1 : 0);
    }
    if (c == 1) {
        static const int mt[8] = {6, 1, 0, 3, 7, 2, 5, 4}; m = mt[b]; cr = 0; dmy = (aa == 4 || (c > 1 && aa != 5)) ? 1 : 0; ad = ea(m);
        if (aa == 4) { wr(ad, A); return mc(m, 0, 1); }
        r = rd(ad);
        switch (aa) { case 0: A |= r; nz(A); break; case 1: A &= r; nz(A); break; case 2: A ^= r; nz(A); break; case 3: adc(r); break; case 5: A = r; nz(A); break; case 6: cmp(A, r); break; case 7: adc(r ^ 255); }
        return mc(m, 0, 0);
    }
    if (c == 2) {
        if (b == 2 && aa < 4) { A = sh(aa, A); return 2; }
        int mt[8] = {0, 1, -1, 3, -1, (aa == 4 || aa == 5) ? 8 : 2, -1, aa == 5 ? 5 : 4}; m = mt[b]; if (m < 0) return 2;
        cr = 0; dmy = (aa == 4 || (c > 1 && aa != 5)) ? 1 : 0; ad = ea(m);
        if (aa == 4) { wr(ad, X); return mc(m, 0, 1); }
        r = rd(ad);
        if (aa == 5) { X = r; nz(X); return mc(m, 0, 0); }
        wr(ad, r); if (aa < 4) k = sh(aa, r); else { k = (r + (aa == 6 ? -1 : 1)) & 255; nz(k); }
        wr(ad, k); return mc(m, 1, 0);
    }
    if (c == 0) {
        static const int mt[8] = {0, 1, -1, 3, -1, 2, -1, 4}; m = mt[b]; if (m < 0) return 2;
        cr = 0; dmy = (aa == 4 || (c > 1 && aa != 5)) ? 1 : 0; ad = ea(m);
        if (aa == 4) { wr(ad, Y); return mc(m, 0, 1); }
        r = rd(ad);
        if (aa == 1) { if (b == 1 || b == 3) p = (p & 0x3d) | (r & 0xc0) | ((A & r) ? 0 : 2); } else if (aa == 5) { Y = r; nz(Y); } else if (aa > 5 && b < 4) cmp(aa == 6 ? Y : X, r);
        return mc(m, 0, 0);
    }
    if (c == 3) {
        if (b == 2) {
            r = fp();
            switch (aa) {
                case 0: case 1: A &= r; nz(A); p = (p & ~1) | A >> 7; break;
                case 2: A &= r; p = (p & ~1) | (A & 1); A >>= 1; nz(A); break;
                case 3: A &= r; A = A >> 1 | (p & 1) << 7; nz(A); p = (p & ~0x41) | (A >> 6 & 1) | (((A >> 6 ^ A >> 5) & 1) << 6); break;
                case 4: A = (A | 0xee) & X & r; nz(A); break;
                case 5: A = X = (A | 0xee) & r; nz(A); break;
                case 6: k = (A & X) - r; p = (p & ~1) | ((A & X) >= r ? 1 : 0); X = k & 255; nz(X); break;
                case 7: adc(r ^ 255);
            }
            return 2;
        }
        int mt[8] = {6, 1, -1, 3, 7, (aa == 4 || aa == 5) ? 8 : 2, 5, (aa == 4 || aa == 5) ? 5 : 4}; m = mt[b];
        cr = 0; dmy = (aa == 4 || (c > 1 && aa != 5)) ? 1 : 0; ad = ea(m);
        if (aa == 4) { wr(ad, A & X); return mc(m, 0, 1); }
        r = rd(ad);
        if (aa == 5) { A = X = r; nz(A); return mc(m, 0, 0); }
        wr(ad, r);
        switch (aa) {
            case 0: k = sh(0, r); wr(ad, k); A |= k; nz(A); break;
            case 1: k = sh(1, r); wr(ad, k); A &= k; nz(A); break;
            case 2: k = sh(2, r); wr(ad, k); A ^= k; nz(A); break;
            case 3: k = sh(3, r); wr(ad, k); adc(k); break;
            case 6: k = r - 1 & 255; wr(ad, k); cmp(A, k); break;
            case 7: k = r + 1 & 255; wr(ad, k); adc(k ^ 255);
        }
        return mc(m, 1, 0);
    }
    return 2;
}

} // namespace nes
