// Included by nes_core.cpp (after core_gmap.inl). Expansion audio of the generic mappers: Konami VRC6, Namco 163, Sunsoft 5B and Konami VRC7 (OPLL).
// Each chip is stepped once per CPU cycle by gAudTick() and leaves its current output (in "APU mixer units") in gAo, which the APU adds
// to the sample sum. The levels follow the NESdev wiki mixing notes; they are approximations, not measured.
namespace nes {

// ---- VRC6 ----------------------------------------------------------------------------------------------------
static void v6Write(int reg, int ch, int d) {            // reg 0..3 within a channel block, ch 0/1 pulses, 2 saw
    GV6& v = gs.v6;
    if (ch < 2) {
        if (reg == 0) { v.vol[ch] = d & 15; v.duty[ch] = d >> 4 & 7; v.cst[ch] = d >> 7 & 1; }
        else if (reg == 1) v.per[ch] = (v.per[ch] & 0xf00) | d;
        else if (reg == 2) { v.per[ch] = (v.per[ch] & 0xff) | (d & 15) << 8; v.en[ch] = d >> 7 & 1; if (!v.en[ch]) v.st[ch] = 0; }
    } else {
        if (reg == 0) v.sRate = d & 63;
        else if (reg == 1) v.sPer = (v.sPer & 0xf00) | d;
        else if (reg == 2) { v.sPer = (v.sPer & 0xff) | (d & 15) << 8; v.sEn = d >> 7 & 1; if (!v.sEn) { v.sAcc = 0; v.sSt = 0; } }
    }
}
static inline int v6Period(int p) { GV6& v = gs.v6; return (v.shift == 2 ? p >> 8 : v.shift == 1 ? p >> 4 : p) + 1; }
static double v6Tick() {
    GV6& v = gs.v6; double o = 0;
    if (!v.halt) {
        for (int c = 0; c < 2; c++) if (v.en[c] && --v.tm[c] <= 0) { v.tm[c] = v6Period(v.per[c]); v.st[c] = (v.st[c] + 1) & 15; }
        if (v.sEn && --v.sTm <= 0) {
            v.sTm = v6Period(v.sPer) * 2;
            v.sSt = (v.sSt + 1) % 7; if (v.sSt == 0) v.sAcc = 0; else v.sAcc = (v.sAcc + v.sRate) & 255;
        }
    }
    for (int c = 0; c < 2; c++) if (v.en[c] && (v.cst[c] || v.st[c] <= v.duty[c])) o += v.vol[c];
    if (v.sEn) o += v.sAcc >> 3;
    return o * 0.00845;
}

// ---- Namco 163 -----------------------------------------------------------------------------------------------
static double n1Tick() {
    GN1& n = gs.n1; u8* m = gs.iram; int nc = (m[0x7f] >> 4 & 7) + 1;
    if (++n.cnt >= 15) {
        n.cnt = 0; if (n.cur >= nc) n.cur = 0;
        int ch = 7 - n.cur, b = 0x40 + ch * 8;
        int freq = m[b] | m[b + 2] << 8 | (m[b + 4] & 3) << 16, len = 256 - (m[b + 4] & 0xfc);
        int phase = m[b + 1] | m[b + 3] << 8 | m[b + 5] << 16;
        phase = (int)(((int64_t)phase + freq) % ((int64_t)len << 16));
        m[b + 1] = (u8)phase; m[b + 3] = (u8)(phase >> 8); m[b + 5] = (u8)(phase >> 16);
        int ad = ((phase >> 16) + m[b + 6]) & 0xff, by = m[ad >> 1], s = ad & 1 ? by >> 4 : by & 15;
        n.out[ch] = (s - 8) * (m[b + 7] & 15);
        n.cur++;
    }
    int sum = 0; for (int i = 0; i < nc; i++) sum += n.out[7 - i];
    return sum * 0.0016 * 1.0 / (nc > 1 ? std::sqrt((double)nc) : 1.0);
}

// ---- Sunsoft 5B (AY-3-8910 core) -----------------------------------------------------------------------------
static double s5Level(int n) { return n ? std::pow(10.0, -(15 - n) * 3.0 / 20.0) : 0.0; }
static double s5Tick() {
    GS5& s = gs.s5; u8* r = gs.ayr;
    if (++s.div >= 16) {
        s.div = 0;
        for (int c = 0; c < 3; c++) { int per = (r[c * 2] | (r[c * 2 + 1] & 15) << 8); if (per < 1) per = 1; if (++s.tm[c] >= per) { s.tm[c] = 0; s.st[c] ^= 1; } }
        int np = r[6] & 31; if (np < 1) np = 1;
        if (++s.ntm >= np) { s.ntm = 0; if (!s.lfsr) s.lfsr = 1; s.lfsr = (s.lfsr >> 1) | (((s.lfsr ^ s.lfsr >> 3) & 1) << 16); }
        int ep = r[11] | r[12] << 8; if (ep < 1) ep = 1;
        if (s.eOn && !s.eHold && ++s.etm >= ep) {
            s.etm = 0; s.eLvl += s.eDir ? 1 : -1;
            if (s.eLvl > 15 || s.eLvl < 0) {
                int sh = r[13] & 15; bool C = sh & 8, att = sh & 4, alt = sh & 2, hold = sh & 1;
                if (!C) { s.eLvl = 0; s.eHold = 1; }
                else if (hold) { s.eLvl = (att != alt) ? 15 : 0; s.eHold = 1; }
                else { if (alt) s.eDir ^= 1; s.eLvl = s.eDir ? 0 : 15; }
            }
        }
        double o = 0; int mix = r[7];
        for (int c = 0; c < 3; c++) {
            bool t = (mix >> c & 1) || s.st[c], nz = (mix >> (c + 3) & 1) || (s.lfsr & 1);
            if (t && nz) o += s5Level(r[8 + c] & 16 ? s.eLvl : r[8 + c] & 15);
        }
        gAo = o * 0.09;
    }
    return gAo;
}
static void s5Env() { GS5& s = gs.s5; int sh = gs.ayr[13] & 15; s.eOn = 1; s.eHold = 0; s.etm = 0; s.eDir = (sh & 4) ? 1 : 0; s.eLvl = s.eDir ? 0 : 15; }

// ---- VRC7 (OPLL subset: 6 channels, built-in instruments) -----------------------------------------------------
static const u8 V7P[16][8] = {
    {0, 0, 0, 0, 0, 0, 0, 0},
    {0x03, 0x21, 0x05, 0x06, 0xE8, 0x81, 0x42, 0x27}, {0x13, 0x41, 0x14, 0x0D, 0xD8, 0xF6, 0x23, 0x12}, {0x11, 0x11, 0x08, 0x08, 0xFA, 0xB2, 0x20, 0x12},
    {0x31, 0x61, 0x0C, 0x07, 0xA8, 0x64, 0x61, 0x27}, {0x32, 0x21, 0x1E, 0x06, 0xE1, 0x76, 0x01, 0x28}, {0x02, 0x01, 0x06, 0x00, 0xA3, 0xE2, 0xF4, 0xF4},
    {0x21, 0x61, 0x1D, 0x07, 0x82, 0x81, 0x11, 0x07}, {0x23, 0x21, 0x22, 0x17, 0xA2, 0x72, 0x01, 0x17}, {0x35, 0x11, 0x25, 0x00, 0x40, 0x73, 0x72, 0x01},
    {0xB5, 0x01, 0x0F, 0x0F, 0xA8, 0xA5, 0x51, 0x02}, {0x17, 0xC1, 0x24, 0x07, 0xF8, 0xF8, 0x22, 0x12}, {0x71, 0x23, 0x11, 0x06, 0x65, 0x74, 0x18, 0x16},
    {0x01, 0x02, 0xD3, 0x05, 0xC9, 0x95, 0x03, 0x02}, {0x61, 0x63, 0x0C, 0x00, 0x94, 0xC0, 0x33, 0xF6}, {0x21, 0x72, 0x0D, 0x00, 0xC1, 0xD5, 0x56, 0x06}};
static const double V7ML[16] = {.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15};
static double v7Rate(int r, int rof) { if (r <= 0) return 0; int rr = std::min(15, r + (rof >> 2)); return 96.0 / (39.28 / std::pow(2.0, rr - 1) * 49716.0); }
static void v7Env(GOp& o, int rof, int ar, int dr, int sl, int rr, int egt, int sus) {
    switch (o.stg) {
    case 1:
        if (!ar) break;
        { int a = std::min(15, ar + (rof >> 2)); if (a >= 15) o.lvl = 0; else { double tau = 2.826 / std::pow(2.0, a - 1) / 4; o.lvl -= o.lvl * (1 - std::exp(-1 / (tau * 49716))) + 0.01; } }
        if (o.lvl <= 0) { o.lvl = 0; o.stg = 2; } break;
    case 2: o.lvl += v7Rate(dr, rof); if (o.lvl >= sl * 3.0) { o.lvl = sl * 3.0; o.stg = 3; } break;
    case 3: if (!egt) { o.lvl += v7Rate(rr ? rr : 1, rof); if (o.lvl >= 48) { o.lvl = 48; o.stg = 0; } } break;
    case 4: o.lvl += v7Rate(sus ? 5 : (rr ? rr : 1), rof); if (o.lvl >= 48) { o.lvl = 48; o.stg = 0; } break;
    }
}
static inline double v7Wave(double x, bool rect) { double s = std::sin(6.283185307179586 * (x - std::floor(x))); return rect && s < 0 ? 0 : s; }
static double v7Ksl(int fn, int blk, int k) {      // key scale level attenuation in dB (k = KSL bits: 0 none, 1 3 dB/oct, 2 1.5 dB/oct, 3 6 dB/oct)
    if (!k) return 0;
    static const double Kt[16] = {0, 18, 24, 27.75, 30, 32.25, 33.75, 35.25, 36, 37.5, 38.25, 39, 39.75, 40.5, 41.25, 42};
    double a = Kt[fn >> 5 & 15] - 6.0 * (7 - blk); if (a < 0) a = 0;
    return a / (k == 1 ? 2.0 : k == 2 ? 4.0 : 1.0);
}
static void v7Sample() {
    GV7& v = gs.v7; double sum = 0;
    v.lfoA += 3.7 / 49716.0; v.lfoP += 6.4 / 49716.0;
    double am = 0.5 * (1 + std::sin(6.283185307179586 * v.lfoA)) * 4.8, vib = 1 + 0.008 * std::sin(6.283185307179586 * v.lfoP);
    for (int c = 0; c < 6; c++) {
        GOp& m = v.op[c][0]; GOp& k = v.op[c][1];
        if (m.stg == 0 && k.stg == 0) continue;
        u8 b[8]; if (v.ins[c] == 0) memcpy(b, v.reg, 8); else memcpy(b, V7P[v.ins[c] & 15], 8);
        int fn = v.fn[c], blk = v.blk[c], rofBase = (blk << 1) | (fn >> 8);
        int mr = (b[0] & 16) ? rofBase : rofBase >> 2, cr = (b[1] & 16) ? rofBase : rofBase >> 2;
        v7Env(m, mr, b[4] >> 4, b[4] & 15, b[6] >> 4, b[6] & 15, b[0] >> 5 & 1, v.sus[c]);
        v7Env(k, cr, b[5] >> 4, b[5] & 15, b[7] >> 4, b[7] & 15, b[1] >> 5 & 1, v.sus[c]);
        double base = fn * (double)(1 << blk) / 524288.0;
        m.ph += base * V7ML[b[0] & 15] * ((b[0] & 64) ? vib : 1); k.ph += base * V7ML[b[1] & 15] * ((b[1] & 64) ? vib : 1);
        int fb = b[3] & 7; double fbi = fb ? (m.fb0 + m.fb1) * 0.5 * std::pow(2.0, fb - 6) : 0;
        double ma = (b[2] & 63) * 0.75 + m.lvl + v7Ksl(fn, blk, b[2] >> 6) + ((b[0] & 128) ? am : 0);
        double mo = m.stg ? v7Wave(m.ph + fbi, b[3] & 8) * std::pow(10.0, -ma / 20.0) : 0;
        m.fb1 = m.fb0; m.fb0 = mo;
        double ca = v.vol[c] * 3.0 + k.lvl + v7Ksl(fn, blk, b[3] >> 6) + ((b[1] & 128) ? am : 0);
        double co = k.stg ? v7Wave(k.ph + mo * 2.0, b[3] & 16) * std::pow(10.0, -ca / 20.0) : 0;
        sum += co;
    }
    v.last = sum * 0.10;
}
static void v7Write(int sel, int d) {
    GV7& v = gs.v7; sel &= 0x3f; v.reg[sel] = (u8)d;
    int c = sel & 15; if (c > 5) return;
    if (sel >= 0x10 && sel <= 0x15) v.fn[c] = (v.fn[c] & 0x100) | d;
    else if (sel >= 0x20 && sel <= 0x25) {
        v.fn[c] = (v.fn[c] & 0xff) | (d & 1) << 8; v.blk[c] = d >> 1 & 7; v.sus[c] = d >> 5 & 1; int key = d >> 4 & 1;
        if (key && !v.key[c]) for (int o = 0; o < 2; o++) { v.op[c][o].stg = 1; v.op[c][o].ph = 0; if (v.op[c][o].lvl <= 0 || v.op[c][o].lvl > 48) v.op[c][o].lvl = 48; }
        else if (!key && v.key[c]) for (int o = 0; o < 2; o++) if (v.op[c][o].stg) v.op[c][o].stg = 4;
        v.key[c] = key;
    } else if (sel >= 0x30 && sel <= 0x35) { v.ins[c] = d >> 4; v.vol[c] = d & 15; }
}
static double v7Tick() { GV7& v = gs.v7; if (++v.cnt >= 36) { v.cnt = 0; v7Sample(); } return (gs.r[11] & 0x40) ? 0 : v.last; }

// ---- dispatcher ----------------------------------------------------------------------------------------------
static void gAudTick() {
    switch (mapper) {
    case 24: case 26: gAo = v6Tick(); break;
    case 19: if (!(gs.r[0] & 0x40)) gAo = n1Tick(); else gAo = 0; break;
    case 69: gAo = s5Tick(); break;
    case 85: gAo = v7Tick(); break;
    default: gAo = 0;
    }
}

} // namespace nes
