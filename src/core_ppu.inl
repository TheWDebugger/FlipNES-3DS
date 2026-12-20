// Included by nes_core.cpp. PPU, ported from FlipNES v1.95.
namespace nes {

static int ntA(int a) { int n = a >> 10 & 3; return ((one >= 0 ? one : vert ? (n & 1) : (n >> 1)) << 10) | (a & 0x3ff); }
static inline u8& ntRef(int a) { if (mapper == 186 && (a & 0x800)) return sbNtExt[a & 0x7ff]; return vram[ntA(a)]; }   // Study Box: nametables 2 and 3 live in their own RAM
static int ppuRd(int a) {
    a &= 0x3fff;
    if (vsOn && a >= 0x2000 && a < 0x3f00) return vsNt[a & 0xfff];
    if (gm) return a < 0x2000 ? gchrRd(a) : a < 0x3f00 ? gNtRd(a) : (a &= 31, (a & 0x13) == 0x10 ? pram[a & 15] : pram[a]);
    if (a < 0x2000) return CHR(mapper == 4 ? mmcChr(a) : mapper == 1 ? m1chr(a) : mapper == 90 ? jyC[a >> 10] + (a & 0x3ff) : mapper == 5 ? m5chr(a) : (mapper == 3 ? chrB << 13 : 0) + a);
    if (a < 0x3f00) return mapper == 90 ? jyNtRd(a) : mapper == 5 ? m5NtRd(a) : ntRef(a);
    a &= 31; if ((a & 0x13) == 0x10) a &= 15; return pram[a];
}
static void ppuWr(int a, int d) {
    a &= 0x3fff;
    if (vsOn && a >= 0x2000 && a < 0x3f00) { vsNt[a & 0xfff] = (u8)d; return; }
    if (gm) { if (a < 0x2000) gchrWr(a, d); else if (a < 0x3f00) gNtWr(a, d); else { a &= 31; if ((a & 0x13) == 0x10) a &= 15; pram[a] = (u8)d; } return; }
    if (a < 0x2000) {
        if (chrRam) { int i = mapper == 4 ? mmcChr(a) : mapper == 1 ? m1chr(a) : mapper == 90 ? jyC[a >> 10] + (a & 0x3ff) : mapper == 5 ? m5chr(a) : a; if ((size_t)i < chr.size()) chr[i] = (u8)d; }
    } else if (a < 0x3f00) { if (mapper == 90) jyNtWr(a, d); else if (mapper == 5) m5NtWr(a, d); else ntRef(a) = (u8)d; }
    else { a &= 31; if ((a & 0x13) == 0x10) a &= 15; pram[a] = (u8)d; }
}
static inline int pdotI() { return (int)std::floor(pdot); }
static bool rendNow() { if (!(mask & 24)) return false; int L = (int)std::floor(pdot / 341) % SL; return L < 240 || L == SL - 1; }
static void incV() {
    if (!rendNow()) { v = (v + (ctrl & 4 ? 32 : 1)) & 0x7fff; return; }
    if ((v & 31) == 31) v = (v & ~31) ^ 0x400; else v++;
    if ((v & 0x7000) != 0x7000) v += 0x1000;
    else { v &= ~0x7000; int y = (v & 0x3e0) >> 5; if (y == 29) { y = 0; v ^= 0x800; } else if (y == 31) y = 0; else y++; v = (v & ~0x3e0) | y << 5; }
    v &= 0x7fff;
}
static void ppuSync() { ppuRun(pdotI() + DE_SO); }

static int ppuR(int r) {
    ppuSync();
    if (r == 2) {
        int s = vbl << 7 | s0 << 6 | ovf << 5 | (pb & 31);
        if (vsOn && vsPpuT >= 9 && vsPpuT <= 11) s = vsPpuT == 9 ? (s & 0xc0) | 0x3d : (s & 0xe0) | (vsPpuT == 10 ? 0x1c : 0x1b);   // RC2C05 identification value
        int cur = pdotI() - 1;
        if (!vSetD && cur >= 82181) { vSetD = 1; nmi = 0; icN = 0; }
        else if (vSetD && cur <= 82183 && cur >= 82182) { nmi = 0; icN = 0; }
        vbl = 0; nOc = 0; w = 0; pset(s, 0xe0); return s;
    }
    if (r == 4) {
        int q = oam[oa] & ((oa & 3) == 2 ? 0xe3 : 255);
        if ((mask & 24) && !bySpr) {
            ppuRun(pdotI() + DE_SO + SK4);
            int cd = pdotI() - 1 + SK4, L0 = (int)std::floor(cd / 341.0), d = cd - L0 * 341, L = L0 % SL;
            if (L < 240 || L == SL - 1) {
                if (d >= 257 && d <= 320) { int st = (d - 257) & 7; q = sec[(((d - 257) >> 3) * 4 + (st > 3 ? 3 : st) - secSkip) & 31]; }
                else if (d > 320 && secSkip) q = sec[(32 - secSkip) & 31];
                else q = cpBuf;
            }
        } else if (mask & 24) {
            int L0 = (int)std::floor(pdot / 341); double d = pdot - L0 * 341; int L = L0 % SL;
            if ((L < 240 || L == SL - 1) && ((d >= .5 && d < 64.5) || (d >= 256.5 && d < 320.5))) q = 255;
            else if (L < 240 && d >= 64.5 && d < 256.5) q = oam[((int)std::floor((d - 64.5) / 2) * 4) & 255];
        }
        pset(q, 255); return q;
    }
    if (r == 7) {
        int a = v & 0x3fff, o;
        if ((mk & 24) && (ey < 240 || ey == SL - 1)) { rdAbs = (i64)ey * 341 + ex; rdAd = a; }
        if (a >= 0x3f00) {
            o = ppuRd(a); if (mask & 1) o &= 0x30;
            buf = gm ? gNtRd(a) : mapper == 90 ? jyNtRd(a) : mapper == 5 ? m5NtRd(a) : ntRef(a);
        } else {
            o = buf; int rv = ppuRd(a);
            if ((mk & 24) && (ey < 240 || ey == SL - 1)) { ppuRun(pdotI() + DE_SO + K7); buf = busV; } else buf = rv;
        }
        incV();
        if (a >= 0x3f00) { pset(o, 0x3f); o = (o & 0x3f) | (pb & 0xc0); } else pset(o, 255);
        return o;
    }
    return pb;
}
static void ppuW(int r, int d) {
    if (vsOn && vsRegSwap && r < 2) r ^= 1;        // the RC2C05 swaps PPUCTRL and PPUMASK (when the game code was written for that)
    ppuSync(); pset(d, 255);
    if ((r < 2 || r == 5 || r == 6) && cyc < pRstUntil) return;
    switch (r) {
        case 0:
            if (!(ctrl & 128) && (d & 128) && nOc) nmi = 1;
            if ((ctrl & 128) && !(d & 128) && nSet && pdot >= 82182 && pdot < 82185) nmi = 0;
            ctrl = d; t = (t & 0x73ff) | (d & 3) << 10; break;
        case 1: oamCorr(mask, d, pdotI()); mask = d; mkP = d; mkAt = pdotI() + DE_SO + DE_MD; if (!DE_MD) { mk = d; mkP = -1; } break;
        case 3: oa = d; break;
        case 4: if (rendNow()) oa = ((oa & 0xfc) + 4) & 255; else { oam[oa] = (u8)d; oa = oa + 1 & 255; } break;
        case 5: if (!w) { t = (t & 0x7fe0) | d >> 3; fx = d & 7; } else t = (t & 0xc1f) | (d & 7) << 12 | (d & 0xf8) << 2; w ^= 1; break;
        case 6: if (!w) t = (t & 0xff) | (d & 0x3f) << 8; else { t = (t & 0x7f00) | d; if (DE_VD) { vP = t; vPAt = pdotI() + DE_SO + DE_VD; } else v = t; } w ^= 1; break;
        case 7: ppuWr(v & 0x3fff, d); incV();
    }
}

static int deRd(int a) { if (mapper != 5) return ppuRd(a); m5ms = ctrl & 32 ? 1 : -1; int r = ppuRd(a); m5ms = -1; return r; }

static int deM5(int x, int y) {
    mxM = 0;
    int i = x >= 321 ? (x <= 328 ? 0 : 1) : ((x - 1) >> 3) + 2, ly = x >= 321 ? (y == SL - 1 ? 0 : y + 1) : y;
    int nch = (int)(chr.size() >> 12); if (!nch) nch = 1;
    if (m5se && (m5ss ? i >= m5st : i < m5st)) {
        int sy = (m5sy + ly) % 240, rr = sy >> 3, e = i & 31, o = (((m5s2 | m5hi << 8) % nch) << 12) | (m5ex[rr << 5 | e] * 16 + (sy & 7));
        ntL = m5ex[rr << 5 | e]; mxAt = m5ex[0x3c0 | (rr >> 2) << 3 | e >> 2] >> ((rr & 2) << 1 | (e & 2)) & 3; mxLo = CHR(o); mxHi = CHR(o + 8); mxM = 1; return 1;
    }
    if (m5xm == 1) {
        int cxx = v & 31, cy = v >> 5 & 31, n = v >> 10 & 3, eb = m5ex[cy << 5 | cxx], tile = ppuRd(0x2000 | n << 10 | cy << 5 | cxx);
        int o = ((((eb & 63) | m5hi << 6) % nch) << 12) | (tile * 16 + (v >> 12 & 7));
        ntL = tile; mxAt = eb >> 6; mxLo = CHR(o); mxHi = CHR(o + 8); mxM = 1; return 1;
    }
    return 0;
}

static void ppuRun(int tgt) {
    if (tgt > SL * 341) tgt = SL * 341;
    int y = ey, x = ex, cur = y * 341 + x;
    while (cur < tgt) {
        if (mkP >= 0 && cur >= mkAt) { mk = mkP; mkP = -1; }
        if (vP >= 0 && cur >= vPAt) { v = vP; vP = -1; }
        if (y >= 240 && y < SL - 1) {
            int nx = (y + 1) * 341; if (nx > tgt) nx = tgt;
            if ((mkP >= 0 && mkAt < nx) || (vP >= 0 && vPAt < nx)) { nx = std::min(nx, std::min(mkP >= 0 ? mkAt : 1000000000, vP >= 0 ? vPAt : 1000000000)); if (nx <= cur) nx = cur + 1; }
            cur = nx; y = cur / 341; x = cur - y * 341; continue;
        }
        const bool pre = y == SL - 1;
        if (x >= 258 && x < 321 && (bySpr || !(mk & 24))) {
            int nx = y * 341 + 321;
            if (pre) { if (x < 280) nx = y * 341 + 280; else if (x <= 304) nx = 0; }
            if (nx) {
                if (nx > tgt) nx = tgt;
                int pm = std::min(mkP >= 0 ? mkAt : 1000000000, vP >= 0 ? vPAt : 1000000000); if (pm < nx) nx = std::max(pm, cur + 1);
                if (!bySpr) for (int q = cur; q < nx; q++) { int xx = q - y * 341; if (xx >= 257 && xx <= 320 && ((xx - 257) & 7) < 4) secSkip++; }
                cur = nx; x = cur - y * 341; continue;
            }
        }
        if (x == 0) secSkip = 0;
        if (x > 0) {
            const int m = mk;
            if (x == 321 && (m & 24)) oFz = 1;
            if ((m & 24) && (x == 63 || x == 255 || x == 339)) oFz = 0;
            if (x == 339 && !(m & 24)) memset(sXc, 0, sizeof sXc);
            if ((m & 24) && !bySpr && (y < 240 || pre)) {
                if (x <= 256) { if (!pre) sprEv(x, y); else if (x <= 64) { sec[(x - 1) >> 1] = 255; sCount = 0; s0Vis = 0; } }
                else if (x <= 320) {
                    oa = 0; if (x >= 264 && !((x - 264) & 7)) sprLd((x - 264) >> 3, y, pre);
                    int ph_ = (x - 257 - BD) & 7;
                    if (ph_ == 1 || ph_ == 3) busV = ppuRd(0x2000 | ((x == 258 ? vPre : v) & 0xfff)); else if (ph_ == 5) busV = bLo; else if (ph_ == 7) busV = bHi;
                }
            }
            if (x <= 256 && !pre) {
                int px = x - 1, idx = 0;
                if ((m & 8) && (px >= 8 || (m & 2) || byL8)) {
                    int sh = 15 - fx, c = (bgHi >> sh & 1) << 1 | (bgLo >> sh & 1);
                    if (c) idx = ((atHi >> (7 - fx) & 1) << 1 | (atLo >> (7 - fx) & 1)) << 2 | c;
                }
                int sv = 0, sbk = 0, z = 0;
                for (int i = 0, nS = bySpr ? sCnt : 8; i < nS; i++) {
                    if (sXc[i] > 0) { sXc[i]--; continue; }
                    int b = (sHi[i] >> 7 & 1) << 1 | (sLo[i] >> 7 & 1);
                    if (m & 24) { sLo[i] = (u8)(sLo[i] << 1); sHi[i] = (u8)(sHi[i] << 1); }
                    if (b && !sv) { sv = 16 | (sAt[i] & 3) << 2 | b; sbk = sAt[i] >> 5 & 1; if (i == 0 && s0f) z = 1; }
                }
                if (!(m & 16) || (px < 8 && !(m & 4) && !byL8)) { sv = 0; z = 0; }
                if (z && idx && px < 255 && (m & 24) == 24) s0 = 1;
                if (sv && (!sbk || !idx)) idx = sv;
                int k = (pram[idx] & (m & 1 ? 0x30 : 63)) | (m >> 5 & 7) << 6, o = y * 256 + px;
                pxi[o] = (u16)k; fb[o] = pcol(k);
            }
            if (m & 24) {
                if (x >= 338) busV = ppuRd(0x2000 | (v & 0xfff));
                if (x <= 256 || (x >= 321 && x <= 337)) {
                    int ph_ = x & 7;
                    if (ph_ == 1) { if ((x >= 9 && x <= 257) || x == 329 || x == 337) { bgLo = (bgLo & 0xff00) | loL; bgHi = (bgHi & 0xff00) | hiL; latL = atL & 1; latH = atL >> 1; } }
                    if (x <= 257 || (x >= 322 && x <= 336)) { bgLo = (bgLo << 1 | DE_SI) & 0xffff; bgHi = (bgHi << 1 | DE_SI) & 0xffff; atLo = (atLo << 1 | latL) & 255; atHi = (atHi << 1 | latH) & 255; }
                    if (x <= 337) {
                        switch (ph_) {
                            case 1: dNA = (rdAd < 0x3000 ? 0 : cur - rdAbs) == 1 ? (0x3f00 | (rdAd & 15)) : (0x2000 | (v & 0xfff)); break;
                            case 2: if (mapper == 5 && (m5se || m5xm == 1) && deM5(x, y)) break; mxM = 0; ntL = busV = ppuRd(dNA); break;
                            case 3: atA = (rdAd < 0x3000 ? 0 : cur - rdAbs) == 1 ? (0x3f00 | (rdAd & 15)) : (0x23c0 | (v & 0xc00) | (v >> 4 & 0x38) | (v >> 2 & 7)); atS = (v >> 4 & 4) | (v & 2); break;
                            case 4: atL = mxM ? mxAt : ((busV = ppuRd(atA)) >> atS & 3); break;
                            case 5: paA = (rdAd < 0x3000 ? 0 : cur - rdAbs) == 1 ? (0x3f00 | (rdAd & 15)) : ((ctrl & 16 ? 0x1000 : 0) + ntL * 16 + (v >> 12 & 7)); break;
                            case 7: hiA = (rdAd < 0x3000 ? 0 : cur - rdAbs) == 1 ? (0x3f00 | (rdAd & 15)) : paA + 8; break;
                            case 6: loL = mxM ? mxLo : (busV = deRd(paA)); break;
                            case 0: hiL = mxM ? mxHi : deRd(hiA);
                                if (x <= 256 || x == 328 || x == 336) { if ((v & 31) == 31) { v &= ~31; v ^= 0x400; } else v++; }
                                break;
                        }
                    }
                }
                if (x == 256) {
                    if ((v & 0x7000) != 0x7000) v += 0x1000;
                    else { v &= ~0x7000; int cy = (v & 0x3e0) >> 5; if (cy == 29) { cy = 0; v ^= 0x800; } else if (cy == 31) cy = 0; else cy++; v = (v & ~0x3e0) | cy << 5; }
                }
                else if (x == 257) { vPre = v; v = (v & ~0x41f) | (t & 0x41f); if (bySpr) deSpritesB(pre ? 0 : y + 1); }
                else if (pre && x == 280) v = (v & ~0x7be0) | (t & 0x7be0);
                else if (pre && x > 280 && x <= 304) v = (v & ~0x7be0) | (t & 0x7be0);
            }
            if (pre && x == 339 && oddF && SL == 262 && (m & 8) && !vsOn) {   // RGB PPUs never skip the dot
                 x = 340; cur++; debt -= 1 / DOT; }
        }
        x++; cur++; if (x >= 341) { x = 0; y++; }
    }
    ey = y; ex = x;
}

static void oamCorr(int a, int b, int cur) {
    int was = a & 24, is = b & 24; if (was == is || (was && is)) return;
    if (is) { oamEn = cur; return; }
    int dur = cur - oamEn; if (dur < 0) dur += SL * 341;
    if (dur >= 32) for (int r = 1; r < 32; r++) if (oamCr[r]) { oamCr[r] = 0; for (int i = 0; i < 8; i++) oam[r * 8 + i] = oam[i]; }
    int y = cur / 341, x = cur - y * 341; y %= SL;
    if ((y < 240 || y == SL - 1) && x >= 1 && x <= 256) oamCr[(x + 1 >> 3) & 31] = 1;
}
static void sprEv(int x, int y) {
    if (x <= 64) { cpBuf = 255; sec[(x - 1) >> 1] = 255; return; }
    if (x == 65) { s0Add = 0; inRg = 0; seA = 0; ovBug = 0; cpDone = 0; fcDone = 0; sp0N = oa >> 2; }
    else if (x == 256) { s0Vis = s0Add; sCount = seA >> 2; }
    if (x & 1) {
        if (!cpDone) rdA = oa;
        cpBuf = oam[oa] & ((oa & 3) == 2 ? 0xe3 : 255);
        if (seA >= 32 && !cpDone && (inRg || (y - cpBuf >= 0 && y - cpBuf < (ctrl & 32 ? 16 : 8)))) ovf = 1;
        return;
    }
    if (cpDone) { oa = oa + 4 & 255; cpBuf = seA >= 32 ? sec[seA & 31] : (oam[rdA] & ((rdA & 3) == 2 ? 0xe3 : 255)); return; }
    if (!inRg) { int d = y - cpBuf; if (d >= 0 && d < (ctrl & 32 ? 16 : 8)) { inRg = 1; if (seA < 32 && (oa >> 2) == sp0N) s0Add = 1; } }
    if (seA < 32) {
        sec[seA] = (u8)cpBuf;
        if (inRg) {
            oa = oa + 1 & 255; seA++; if (seA >= 32) oFz = 1;
            if (!(seA & 3)) { inRg = 0; if (!fcDone) { fcDone = 1; oa = (oa & 0xfc) | (oa & 3) >> 1; } if (!(oa >> 2)) cpDone = 1; }
        } else { oa = oa + 4 & 255; if (!(oa >> 2)) cpDone = 1; }
    } else {
        cpBuf = sec[seA & 31];
        if (inRg) {
            ovf = 1; oa = oa + 1 & 255;
            if (ovBug == 0) ovBug = 3; else { ovBug--; if (ovBug == 0) { cpDone = 1; oa = oa & 0xfc; } }
        } else { oa = ((oa + 4 & 255) & 0xfc) | (oa + 1 & 3); if (!(oa >> 2)) cpDone = 1; }
    }
}
static void sprLd(int k, int y, bool pre) {
    int b = k << 2;
    if (mapper == 5) m5ms = ctrl & 32 ? 0 : -1;
    bool fz = oFz && !pre; int ry = y - sec[0];
    if (fz ? (ry >= 0 && ry < (ctrl & 32 ? 16 : 8)) : k < sCount) {
        int sy = fz ? sec[0] : sec[b], tl = fz ? sec[0] : sec[b + 1], at = fz ? (sec[0] & 0xe3) : sec[b + 2], ox = fz ? sec[0] : sec[b + 3], big = ctrl & 32, r = y - sy, pa_;
        if (!big) { int rw = (at & 128 ? 7 - (r & 7) : (r & 7)); pa_ = (ctrl & 8 ? 0x1000 : 0) + tl * 16 + rw; }
        else { int rw = (at & 128 ? 15 - (r & 15) : (r & 15)); pa_ = (tl & 1) * 0x1000 + (tl & 0xfe) * 16 + (rw & 8) * 2 + (rw & 7); }
        int lo = ppuRd(pa_), hi = ppuRd(pa_ + 8);
        if (at & 64) { lo = REV[lo]; hi = REV[hi]; }
        bLo = at & 64 ? REV[lo] : lo; bHi = at & 64 ? REV[hi] : hi;
        sLo[k] = (u8)lo; sHi[k] = (u8)hi; sAt[k] = (u8)at; sXc[k] = (u8)ox; if (k == 0) s0f = !!s0Vis;
    } else {
        int r = (y - 255) & (ctrl & 32 ? 15 : 7), pa_;
        if (ctrl & 32) pa_ = 0x1000 + 0xfe * 16 + (r & 8) * 2 + (r & 7); else pa_ = (ctrl & 8 ? 0x1000 : 0) + 0xff * 16 + r;
        bLo = ppuRd(pa_); bHi = ppuRd(pa_ + 8); sLo[k] = 0; sHi[k] = 0; sAt[k] = 0; sXc[k] = 255; if (k == 0) s0f = false;
    }
    m5ms = -1;
}
static void deSpritesB(int L) {
    sCnt = 0; s0f = false;
    if (L >= 240 || !(mk & 16)) return;
    int h = ctrl & 32 ? 16 : 8, ob = oaEv, cnt = 0, mm = ob & 3;
    if (mapper == 5) m5ms = ctrl & 32 ? 0 : -1;
    for (int i = 0; i < 64; i++) {
        if (cnt >= 8 && !bySpr) {
            int r2 = L - (oam[((((ob >> 2) + i) & 63) << 2 | mm) & 255] + 1);
            if (r2 >= 0 && r2 < h) { ovf = 1; break; }
            mm = mm + 1 & 3; continue;
        }
        int ba = ob + i * 4, sy = oam[ba & 255] + 1, at = oam[ba + 2 & 255], ox = oam[ba + 3 & 255], tl = oam[ba + 1 & 255], row = L - sy;
        if (row < 0 || row >= h) continue;
        if (++cnt > 8) { ovf = 1; if (!bySpr) break; }
        if (at & 128) row = h - 1 - row;
        int pa_ = h == 8 ? (ctrl & 8 ? 0x1000 : 0) + tl * 16 + row : (tl & 1) * 0x1000 + (tl & 0xfe) * 16 + (row & 8) * 2 + (row & 7);
        int lo = ppuRd(pa_), hi = ppuRd(pa_ + 8);
        if (at & 64) { lo = REV[lo]; hi = REV[hi]; }
        if (sCnt < 64) { sLo[sCnt] = (u8)lo; sHi[sCnt] = (u8)hi; sAt[sCnt] = (u8)at; sXc[sCnt] = (u8)ox; if (i == 0) s0f = true; sCnt++; }
    }
    m5ms = -1;
}
static void deReset() { ey = ex = 0; bgLo = bgHi = atLo = atHi = latL = latH = ntL = atL = loL = hiL = 0; mk = mask; mkP = -1; vP = -1; sCnt = 0; s0f = false; mxM = 0; }

} // namespace nes
