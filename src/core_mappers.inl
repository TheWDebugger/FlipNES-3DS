// Included by nes_core.cpp. Mappers and FDS, ported from FlipNES v1.95.
namespace nes {

static u32 fnv32(const u8* u, size_t n) { u32 h = 0x811c9dc5u; for (size_t i = 0; i < n; i++) { h ^= u[i]; h *= 16777619u; } return h; }
static std::string hex32(u32 v) { char b[16]; snprintf(b, sizeof b, "%x", v); return b; }

// ---- Mapper 1 (MMC1) ---------------------------------------------------------------------------------
static void m1map() { int m = m1ctl & 3; one = m < 2 ? m : -1; vert = m == 2 ? 1 : 0; }
static void m1reset() { m1s = m1c = 0; m1ctl = 0x0c; m1c0 = m1c1 = m1p = 0; m1ls = -1; m1map(); }
static void m1w(int a, int d) {
    if (stepN == m1ls) return; m1ls = stepN;
    if (d & 128) { m1s = m1c = 0; m1ctl |= 0x0c; m1map(); return; }
    m1s |= (d & 1) << m1c;
    if (++m1c == 5) {
        int vv = m1s; m1s = m1c = 0;
        switch (a >> 13 & 3) { case 0: m1ctl = vv; m1map(); break; case 1: m1c0 = vv; break; case 2: m1c1 = vv; break; default: m1p = vv & 15; }
    }
}
static int m1prg(int a) {
    int n = (int)(prg.size() >> 14); if (n < 1) return 0;
    bool big = n > 16; int o = big ? ((m1c0 >> 4 & 1) << 4) : 0, last = big ? o + 15 : n - 1, md = m1ctl >> 2 & 3, b;
    if (md < 2) b = o + (m1p & 14) + (a >> 14 & 1);
    else if (md == 2) b = a < 0xc000 ? o : o + m1p;
    else b = a < 0xc000 ? o + m1p : last;
    return (b % n) * 16384 + (a & 0x3fff);
}
static int m1chr(int a) {
    int n = std::max(1, (int)(chr.size() >> 12)), b;
    if (m1ctl & 16) b = a < 0x1000 ? m1c0 : m1c1; else b = (m1c0 & 0x1e) | (a >> 12 & 1);
    return (b % n) * 4096 + (a & 0xfff);
}

// ---- Mapper 4 (MMC3) ---------------------------------------------------------------------------------
static int mmcPrg(int a) {
    int n = (int)(prg.size() >> 13); if (n < 1) return 0;
    int s = a >> 13 & 3, m = bsel & 0x40;
    int b = s == 1 ? R[7] : s == 3 ? n - 1 : ((s == 0) == !m ? R[6] : n - 2);
    return (b % n) * 8192 + (a & 0x1fff);
}
static int mmcChr(int a) {
    int s = (a >> 10) ^ ((bsel >> 7 & 1) << 2), b = s < 4 ? ((R[s >> 1] & 254) | (s & 1)) : R[s - 2];
    int n = (int)(chr.size() >> 10); if (n < 1) n = 1;
    return (b % n) * 1024 + (a & 0x3ff);
}
static void mmcW(int a, int d) {
    switch (a & 0xe001) {
        case 0x8000: bsel = d; break; case 0x8001: R[bsel & 7] = d; break; case 0xa000: vert = d & 1 ? 0 : 1; break;
        case 0xc000: mlat = d; break; case 0xc001: mcnt = 0; mrel = 1; break; case 0xe000: men = 0; irq = 0; break; case 0xe001: men = 1; break;
    }
}
static void mmcClk() { if (mcnt == 0 || mrel) { mcnt = mlat; mrel = 0; } else mcnt--; if (mcnt == 0 && men) irq = 1; }

// ---- Mapper 63 (NTDEC multicart) ---------------------------------------------------------------------
static void m63map(int a) {
    int np = (int)(prg.size() >> 13); if (!np) np = 1;
    auto pg = [&](int q) { return q % np * 8192; };
    int s2 = a & 2, b1 = a >> 1 & 2, base = a >> 1 & 0x1fc;
    if (sub63) {
        int n = a >> 2 & 127, tt = (int)(prg.size() >> 14);
        auto bk = [&](int b) { return b < tt ? b * 16384 : -1; };
        int lo = bk(s2 ? (n & 254) : n), hi = bk(s2 ? (n | 1) : n);
        m63p[0] = lo; m63p[1] = lo < 0 ? -1 : lo + 8192; m63p[2] = hi; m63p[3] = hi < 0 ? -1 : hi + 8192; return;
    }
    bool ob = (a & 0x300) == 0x300;
    m63p[0] = ob ? -1 : pg(base | (s2 ? 0 : b1));
    m63p[1] = ob ? -1 : pg(base | (s2 ? 1 : (b1 | 1)));
    m63p[2] = pg(base | (s2 ? 2 : b1));
    m63p[3] = pg(a & 0x800 ? ((a & 0x7c) | ((a & 6) ? 3 : 1)) : (base | (s2 ? 3 : (b1 | 1))));
}
static void m63w(int a) { m63l = a; m63n++; cpro = a >> (sub63 ? 9 : 10) & 1; vert = (a & 1) ^ 1; m63map(a); }

// ---- Mapper 90 (J.Y. Company) ------------------------------------------------------------------------
static void jyNew() { memset(&jy, 0, sizeof jy); }
static void jyUpd() {
    Jy& J = jy; int np = (int)(prg.size() >> 13); if (!np) np = 1;
    auto pg = [&](int q) { return (((q % np) + np) % np) * 8192; };
    int md = J.mode & 3; bool fxd = !(J.mode & 4);
    auto rv = [&](int b) { return md == 3 ? ((b & 1) << 6 | (b & 2) << 4 | (b & 4) << 2 | (b & 8) | (b & 16) >> 2 | (b & 32) >> 4 | (b & 64) >> 6) : b; };
    int r[4]; for (int i = 0; i < 4; i++) r[i] = rv(J.prg[i]);
    int p0, p1, p2, p3;
    if (md == 0) { int b = fxd ? np - 4 : r[3] << 2; p0 = b; p1 = b + 1; p2 = b + 2; p3 = b + 3; }
    else if (md == 1) { int a = r[1] << 1, b = fxd ? np - 2 : r[3] << 1; p0 = a; p1 = a + 1; p2 = b; p3 = b + 1; }
    else { p0 = r[0]; p1 = r[1]; p2 = r[2]; p3 = fxd ? np - 1 : r[3]; }
    jyP[0] = pg(p0); jyP[1] = pg(p1); jyP[2] = pg(p2); jyP[3] = pg(p3);
    jy6 = J.mode & 0x80 ? pg(md == 0 ? (r[3] << 2 | 3) : md == 1 ? (r[3] << 1 | 1) : r[3]) : -1;
    int cm = J.mode >> 3 & 3; bool blockMode = !(J.d003 & 0x20);
    int blk = ((J.d003 & 0x18) >> 2) | (J.d003 & 1), nc = (int)(chr.size() >> 10); if (!nc) nc = 1;
    int sh = 5 + cm, mkk = (1 << sh) - 1, mc = J.d003 & 0x80;
    auto rg = [&](int i) { return blockMode ? ((J.cl[i] & mkk) | blk << sh) : (J.cl[i] | J.ch[i] << 8); };
    auto cp = [&](int i, int q) { jyC[i] = (((q % nc) + nc) % nc) * 1024; };
    if (cm == 0) for (int i = 0; i < 8; i++) cp(i, rg(0) << 3 | i);
    else if (cm == 1) for (int i = 0; i < 4; i++) { cp(i, rg(0) << 2 | i); cp(4 + i, rg(mc ? 0 : 4) << 2 | i); }
    else if (cm == 2) { int s[4] = {0, 2, mc ? 0 : 4, mc ? 2 : 6}; for (int k = 0; k < 4; k++) for (int i = 0; i < 2; i++) cp(k * 2 + i, rg(s[k]) << 1 | i); }
    else for (int i = 0; i < 8; i++) cp(i, rg(i));
    int m = J.d001 & 3;
    for (int i = 0; i < 4; i++) jyN[i] = -((m == 0 ? (i & 1) : m == 1 ? (i >> 1) : m - 2) + 1);
    bool cnt = J.dir == 1 || J.dir == 2; jyCpu = cnt && J.src == 0; jyWr = cnt && J.src == 3;
}
static int jyNtRd(int a) { int o = jyN[a >> 10 & 3]; return o < 0 ? vram[((-o - 1) << 10) | (a & 0x3ff)] : CHR(o + (a & 0x3ff)); }
static void jyNtWr(int a, int d) { int o = jyN[a >> 10 & 3]; if (o < 0) vram[((-o - 1) << 10) | (a & 0x3ff)] = (u8)d; else if (chrRam && (size_t)(o + (a & 0x3ff)) < chr.size()) chr[o + (a & 0x3ff)] = (u8)d; }
static void jyTrig() { if (jy.en) irq = 1; }
static void jyClk() {
    Jy& J = jy; if (J.dir != 1 && J.dir != 2) return;
    int mkk = J.small ? 7 : 255, q = J.pre & mkk; bool fire = false;
    if (J.dir == 1) { q = q + 1 & mkk; fire = q == 0; } else if (q == 0) { q = mkk; fire = true; } else q--;
    J.pre = (J.pre & ~mkk) | q;
    if (fire) { if (J.dir == 1) { J.cnt = J.cnt + 1 & 255; if (J.cnt == 0) jyTrig(); } else { J.cnt = J.cnt - 1 & 255; if (J.cnt == 255) jyTrig(); } }
}
static void jyClkN(int n) { while (n-- > 0) jyClk(); }
static void jyW(int a, int d) {
    Jy& J = jy; int i = a & 7;
    switch (a & 0xf000) {
        case 0x8000: J.prg[i & 3] = d & 0x7f; break;
        case 0x9000: J.cl[i] = d; break;
        case 0xa000: J.ch[i] = d; break;
        case 0xb000: (i < 4 ? J.nl : J.nh)[i & 3] = d; break;
        case 0xc000:
            switch (i) {
                case 0: if (d & 1) J.en = 1; else { J.en = 0; irq = 0; } break;
                case 1: J.dir = d >> 6 & 3; J.small = d >> 2 & 1; J.src = d & 3; break;
                case 2: J.en = 0; irq = 0; break;
                case 3: J.en = 1; break;
                case 4: J.pre = d ^ J.xor_; break;
                case 5: J.cnt = d ^ J.xor_; break;
                case 6: J.xor_ = d; break;
            } break;
        case 0xd000: if (i == 0) J.mode = d; else if (i == 1) J.d001 = d; else if (i == 2) J.d002 = d; else if (i == 3) J.d003 = d;
    }
    jyUpd();
}
static void jyW5(int a, int d) { if (a == 0x5800) jy.m1 = d; else if (a == 0x5801) jy.m2 = d; else if (a == 0x5803) jy.test = d; }
static int jyLow(int a) {
    if (a < 0x6000) { switch (a) { case 0x5000: return 0; case 0x5800: return jy.m1 * jy.m2 & 255; case 0x5801: return jy.m1 * jy.m2 >> 8 & 255; case 0x5803: return jy.test; } return -1; }
    return jy6 >= 0 ? PRG(jy6 + (a & 0x1fff)) : -1;
}
static void jyReset() { jyNew(); jyUpd(); irq = 0; }

// ---- Mapper 5 (MMC5) ---------------------------------------------------------------------------------
static bool m5ok() { return m5p1 == 2 && m5p2 == 1; }
static void m5irqU() { irq = ((m5pend && m5ien) || m5pcmIrq) ? 1 : 0; }
static void m5upd() {
    int np = (int)(prg.size() >> 13); if (!np) np = 1;
    auto rom = [&](int b) { return (b % np) * 8192; };
    auto ramb = [&](int b) { return -((b & 7) * 8192) - 1; };
    auto one_ = [&](int i, int v) { m5p[i] = v & 128 ? rom(v & 127) : ramb(v & 7); };
    u8* r = m5r; int32_t* Pp = m5p;
    if (m5pm == 0) { int b = r[3] & 0x7c; for (int i = 0; i < 4; i++) Pp[i] = rom(b + i); }
    else if (m5pm == 1 || m5pm == 2) {
        int vv = r[1];
        if (vv & 128) { int b = vv & 0x7e; Pp[0] = rom(b); Pp[1] = rom(b + 1); } else { int b = vv & 6; Pp[0] = ramb(b); Pp[1] = ramb(b + 1); }
        if (m5pm == 1) { int b = r[3] & 0x7e; Pp[2] = rom(b); Pp[3] = rom(b + 1); }
        else { one_(2, r[2]); Pp[3] = rom(r[3] & 127); }
    } else { one_(0, r[0]); one_(1, r[1]); one_(2, r[2]); Pp[3] = rom(r[3] & 127); }
}
static int m5chr(int a) {
    int useB = m5ms < 0 ? m5last : m5ms, m = m5cm, b; int32_t* c = m5c;
    if (useB) { int s = a >> 10 & 3; if (m == 3) b = c[8 + s]; else if (m == 2) b = c[9 + (s >> 1) * 2] << 1 | (s & 1); else b = c[11] << 2 | s; }
    else { int s = a >> 10 & 7; if (m == 3) b = c[s]; else if (m == 2) b = c[1 + (s >> 1) * 2] << 1 | (s & 1); else if (m == 1) b = c[3 + (s >> 2) * 4] << 2 | (s & 3); else b = c[7] << 3 | s; }
    int n = (int)(chr.size() >> 10); if (n < 1) n = 1;
    return (b % n) * 1024 + (a & 0x3ff);
}
static int m5NtRd(int a) {
    int s = m5nt[a >> 10 & 3], o = a & 0x3ff;
    if (s < 2) return vram[s << 10 | o];
    if (s == 2) return m5xm < 2 ? m5ex[o] : 0;
    return o < 0x3c0 ? m5ft : (m5fa & 3) * 0x55;
}
static void m5NtWr(int a, int d) {
    int s = m5nt[a >> 10 & 3], o = a & 0x3ff;
    if (s < 2) vram[s << 10 | o] = (u8)d; else if (s == 2 && m5xm < 2) m5ex[o] = (u8)d;
}
static void m5Line(int sl) {
    if (sl >= 240 || !(mask & 24)) { m5in = 0; return; }
    if (!m5in) { m5in = 1; m5cnt = 0; m5pend = 0; }
    else { m5cnt++; if (m5cnt == m5cmp) m5pend = 1; }
    m5irqU();
}
static int m5Rd(int a) {
    if (a >= 0x8000) {
        int o = m5p[a >> 13 & 3]; int vv = o >= 0 ? PRG(o + (a & 0x1fff)) : ((size_t)(-o - 1 + (a & 0x1fff)) < sram.size() ? sram[-o - 1 + (a & 0x1fff)] : 0);
        if (m5pcmRd && a < 0xc000) { if (vv) m5pcm = vv; else if (m5pcmIe) { m5pcmIrq = 1; m5irqU(); } }
        return vv;
    }
    if (a >= 0x6000) { size_t i = m5rb * 8192 + a - 0x6000; return i < sram.size() ? sram[i] : 0; }
    if (a >= 0x5c00) return m5xm >= 2 ? m5ex[a - 0x5c00] : bus;
    switch (a) {
        case 0x5010: { int vv = (m5pcmIrq ? 128 : 0) | m5pcmRd; m5pcmIrq = 0; m5irqU(); return vv; }
        case 0x5015: return (m5a[0].len > 0 ? 1 : 0) | (m5a[1].len > 0 ? 2 : 0);
        case 0x5204: { int vv = (m5pend ? 128 : 0) | (m5in ? 64 : 0); m5pend = 0; m5irqU(); return vv; }
        case 0x5205: return m5ma * m5mb & 255;
        case 0x5206: return m5ma * m5mb >> 8 & 255;
    }
    return bus;
}
static void m5Wr(int a, int d) {
    if (a >= 0x8000) { int o = m5p[a >> 13 & 3]; if (o < 0 && m5ok()) { size_t i = -o - 1 + (a & 0x1fff); if (i < sram.size()) sram[i] = (u8)d; } return; }
    if (a >= 0x6000) { if (m5ok()) { size_t i = m5rb * 8192 + a - 0x6000; if (i < sram.size()) sram[i] = (u8)d; } return; }
    if (a >= 0x5c00) { if (m5xm == 2) m5ex[a - 0x5c00] = (u8)d; else if (m5xm < 2) m5ex[a - 0x5c00] = (u8)(m5in ? d : 0); return; }
    if (a < 0x5008) {
        M5A& c = m5a[a >> 2 & 1]; int rr = a & 3;
        if (rr == 0) { c.duty = d >> 6; c.halt = d >> 5 & 1; c.cst = d >> 4 & 1; c.vol = d & 15; }
        else if (rr == 2) c.tp = (c.tp & 0x700) | d;
        else if (rr == 3) { c.tp = (c.tp & 255) | (d & 7) << 8; if (c.en) c.len = LEN[d >> 3]; c.estart = 1; c.seq = 0; }
        return;
    }
    if (a == 0x5010) { m5pcmRd = d & 1; m5pcmIe = d >> 7 & 1; if (!m5pcmIe) m5pcmIrq = 0; m5irqU(); return; }
    if (a == 0x5011) { if (!m5pcmRd) m5pcm = d; return; }
    if (a == 0x5015) { for (int i = 0; i < 2; i++) { M5A& c = m5a[i]; c.en = d >> i & 1; if (!c.en) c.len = 0; } return; }
    if (a >= 0x5114 && a <= 0x5117) { m5r[a - 0x5114] = (u8)d; m5upd(); return; }
    if (a >= 0x5120 && a <= 0x5127) { m5c[a - 0x5120] = d | m5hi << 8; m5last = 0; return; }
    if (a >= 0x5128 && a <= 0x512b) { m5c[8 + a - 0x5128] = d | m5hi << 8; m5last = 1; return; }
    switch (a) {
        case 0x5100: m5pm = d & 3; m5upd(); break;
        case 0x5101: m5cm = d & 3; break;
        case 0x5102: m5p1 = d & 3; break;
        case 0x5103: m5p2 = d & 3; break;
        case 0x5104: m5xm = d & 3; break;
        case 0x5105: for (int i = 0; i < 4; i++) m5nt[i] = d >> (i * 2) & 3; break;
        case 0x5106: m5ft = d; break;
        case 0x5107: m5fa = d & 3; break;
        case 0x5113: m5rb = d & 7; break;
        case 0x5130: m5hi = d & 3; break;
        case 0x5200: m5se = d >> 7 & 1; m5ss = d >> 6 & 1; m5st = d & 31; break;
        case 0x5201: m5sy = d; break;
        case 0x5202: m5s2 = d; break;
        case 0x5203: m5cmp = d; break;
        case 0x5204: m5ien = d >> 7 & 1; m5irqU(); break;
        case 0x5205: m5ma = d; break;
        case 0x5206: m5mb = d; break;
    }
}
static void m5clk() {
    if (++m5fc >= 7458) {
        m5fc -= 7458;
        for (int k = 0; k < 2; k++) {
            M5A& c = m5a[k];
            if (c.estart) { c.estart = 0; c.env = 15; c.ediv = c.vol; } else if (c.ediv == 0) { c.ediv = c.vol; if (c.env > 0) c.env--; else if (c.halt) c.env = 15; } else c.ediv--;
            if (!c.halt && c.len > 0) c.len--;
        }
    }
    if (odd_) for (int k = 0; k < 2; k++) { M5A& c = m5a[k]; if (c.tm == 0) { c.tm = c.tp; c.seq = c.seq + 1 & 7; } else c.tm--; }
}
static int m5v() { int s = 0; for (int k = 0; k < 2; k++) { M5A& c = m5a[k]; if (c.len && (DUTY[c.duty] >> (7 - c.seq) & 1)) s += c.cst ? c.vol : c.env; } return s; }
static void m5Reset() {
    m5pm = 3; m5cm = 0; m5rb = 0; m5xm = 0; for (int i = 0; i < 4; i++) m5nt[i] = 0; m5ft = m5fa = 0; m5hi = 0; m5last = 0; m5ms = -1; m5p1 = m5p2 = 0;
    m5cmp = m5ien = m5pend = m5in = m5cnt = 0; m5ma = m5mb = 0;
    m5se = m5ss = m5st = m5sy = m5s2 = 0; m5pcm = m5pcmRd = m5pcmIe = m5pcmIrq = 0; m5fc = 0;
    m5r[0] = 0; m5r[1] = 0; m5r[2] = 0; m5r[3] = 0xff; memset(m5c, 0, sizeof m5c); memset(m5ex, 0, sizeof m5ex);
    for (int k = 0; k < 2; k++) m5a[k] = M5A{};
    m5upd(); irq = 0;
}

// ---- Famicom Disk System (mapper 20) -----------------------------------------------------------------
static int crcStep(int c, int b) { c ^= b; for (int i = 0; i < 8; i++) c = c & 1 ? (c >> 1 ^ 0x8408) : c >> 1; return c; }
bool isFdsDisk(const uint8_t* d, size_t n) {
    if (n >= 4 && d[0] == 70 && d[1] == 68 && d[2] == 83 && d[3] == 26) return true;
    return n >= 65500 && n % 65500 == 0 && d[0] == 1 && memcmp(d + 1, "*NINTENDO-HVC*", 14) == 0;
}
bool isFdsBios(const uint8_t* d, size_t n) { return n == 8192 && d[0x1ffd] >= 0xe0; }
static const u32 FDS_OH0 = 0xf38aaea7u, FDS_OH1 = 0x0d01950bu, FDS_PH0 = 0x2300f1e3u, FDS_PH1 = 0x080a0fe8u, FDS_STD_LIC = 0x0d01950bu;
static std::string fdsApplyPatch() {
    if (fdsBiosRaw.empty()) { fdsBios.clear(); fdsBiosOk = false; return "none"; }
    u32 hl = fnv32(&fdsBiosRaw[0x1735], 768), ht = fnv32(&fdsBiosRaw[0xd37], 224);
    fdsBios = fdsBiosRaw; fdsBiosOk = true;
    if (!fdsPatchOn) return "off";
    if (hl == FDS_PH0 && ht == FDS_PH1) return "already";
    if (hl != FDS_OH0 || ht != FDS_OH1) return "unknown";
    memcpy(&fdsBios[0x1735], FDS_PATCH_LOGO, 768); memcpy(&fdsBios[0xd37], FDS_PATCH_TEXT, 224);
    return "applied";
}
static bool fdsLoadImpl(const u8* d, size_t len, std::string& err);
void fdsSetBios(const uint8_t* d, size_t n, bool patchLook, std::string& info) {
    fdsPatchOn = patchLook; fdsBiosRaw.assign(d, d + n);
    std::string pr = fdsApplyPatch();
    info = std::string("FDS BIOS loaded") + (pr == "applied" ? " (FlipNES logo and license message applied)" : (pr == "unknown" && fdsPatchOn) ? " (this BIOS revision is not the one the FlipNES logo is made for, so it is used as it is)" : "") + ".";
    if (fdsPendSet) { fdsPendSet = false; std::vector<u8> x; x.swap(fdsPend); std::string e; if (!fdsLoadImpl(x.data(), x.size(), e)) info = e; else info = "Running FDS disk."; }
}
bool fdsHasBios() { return fdsBiosOk; }
static std::vector<u8> fdsBuild(const u8* raw, size_t rawLen) {
    std::vector<u8> o; const int G0 = 3538, G = 122;
    auto gap = [&](int n) { for (int i = 0; i < n; i++) o.push_back(0); };
    auto blk = [&](int g, const u8* b, size_t n) { gap(g); o.push_back(0x80); int c = crcStep(0, 0x80); for (size_t i = 0; i < n; i++) { o.push_back(b[i]); c = crcStep(c, b[i]); } o.push_back(c & 255); o.push_back(c >> 8); };
    size_t p = 0;
    if (raw[0] == 1) {
        blk(G0, raw, 56); p = 56;
        if (raw[p] == 2) {
            blk(G, raw + p, 2); p += 2;
            while (p + 17 <= rawLen && raw[p] == 3 && raw[p + 16] == 4) {
                int sz = raw[p + 13] | raw[p + 14] << 8; blk(G, raw + p, 16); p += 16;
                size_t e = std::min(rawLen, p + 1 + sz); blk(G, raw + p, e - p); p = e;
            }
        }
    }
    size_t e = rawLen; while (e > p && raw[e - 1] == 0) e--;
    if (e > p) blk(p ? G : G0, raw + p, e - p);
    gap(2048); return o;
}
static bool fdsDump(const std::vector<u8>& st, std::vector<u8>& out) {
    out.assign(65500, 0); size_t o = 0, i = 0;
    auto at = [&](size_t k) { return k < st.size() ? (int)st[k] : -1; };
    auto find = [&]() { while (i < st.size() && st[i] == 0) i++; if (i >= st.size()) return false; i++; return true; };
    auto cp = [&](int n) { for (int k = 0; k < n && o < 65500; k++) { out[o++] = (u8)(at(i) < 0 ? 0 : at(i)); i++; } i += 2; };
    if (!find() || at(i) != 1) return false; cp(56);
    if (!find() || at(i) != 2) return true; cp(2);
    while (find() && at(i) == 3) { int sz = at(i + 13) | at(i + 14) << 8; cp(16); if (!find() || at(i) != 4) break; cp(1 + sz); }
    return true;
}
static int fdsFindLic(const std::vector<u8>& r) {
    size_t p = 58;
    while (p + 17 <= r.size() && r[p] == 3 && r[p + 16] == 4) {
        int sz = r[p + 13] | r[p + 14] << 8;
        if ((r[p + 11] | r[p + 12] << 8) == 0x2800 && sz == 224 && r[p + 15] == 2 && p + 17 + 224 <= r.size() && fnv32(&r[p + 17], 224) == FDS_STD_LIC) return (int)p + 17;
        p += 17 + sz;
    }
    return -1;
}
static FdsLic fdsLicSwap(const std::vector<u8>& r) {
    FdsLic L; const u8* own = &fdsBios[0xd37];
    if (fnv32(own, 224) == FDS_STD_LIC) return L;
    int o = fdsFindLic(r); if (o < 0 || fnv32(&r[o], 224) != FDS_STD_LIC) return L;
    L.has = true; L.orig.assign(r.begin() + o, r.begin() + o + 224); L.q = r; memcpy(&L.q[o], own, 224); L.o = o; return L;
}
static bool fdsLoadImpl(const u8* d, size_t len, std::string& err) {
    if (!fdsBiosOk) { fdsPend.assign(d, d + len); fdsPendSet = true; err = "This is a Famicom Disk System disk. Load the FDS BIOS first (File > FDS BIOS). The disk will start as soon as it is loaded."; return false; }
    bool hdr = d[0] == 70; size_t off = hdr ? 16 : 0; size_t n = hdr && d[4] ? d[4] : (len - off) / 65500;
    if (n < 1 || (len < off + 65500 * n && !(hdr && len > off))) { err = "That does not look like a valid .fds disk image."; return false; }
    fdsRaw.clear(); for (size_t i = 0; i < n; i++) { std::vector<u8> r(65500, 0); size_t s = off + i * 65500, e = std::min(len, off + (i + 1) * 65500); if (s < e) memcpy(r.data(), d + s, e - s); fdsRaw.push_back(std::move(r)); }
    fdsLic.clear(); fdsSides.clear(); fdsDirty.assign(n, 0);
    for (size_t i = 0; i < n; i++) { fdsLic.push_back(fdsLicSwap(fdsRaw[i])); fdsSides.push_back(fdsLic[i].has ? fdsBuild(fdsLic[i].q.data(), fdsLic[i].q.size()) : fdsBuild(fdsRaw[i].data(), fdsRaw[i].size())); }
    fdsIns = 1; fdsSide = 0;
    prg = fdsBios; chr.assign(8192, 0); chrRam = true; mapper = 20; vert = 1; hasRam = 0; romBytes.clear(); memset(fdsRam, 0, sizeof fdsRam);
    sram.assign(8192, 0); sub63 = 0; hasBattery = false;
    romId = "fds" + hex32(fnv32(d, std::min<size_t>(len, 70000)));
    return true;
}
static void fdsReset() { fd = fdNew(); fsa = fsa0(); fLp = 0; irq = 0; }
static void fdsIrq() { irq = (fd.tI | fd.dI) ? 1 : 0; }
static void fdsByte() {
    Fd& f = fd; std::vector<u8>& st = fdsSides[fdsSide];
    if (st.empty() || f.pos >= (int)st.size()) { f.nr = 1; f.eoh = 1; f.pos = 0; f.gap = 0; f.spin = FDS_SPIN * 4; return; }
    if (f.rd) {
        int b = st[f.pos++];
        if (!f.crcEn) { f.gap = 0; f.crc = 0; return; }
        if (!f.gap) { if (b) { f.gap = 1; f.crc = crcStep(0, b); } return; }
        f.crc = crcStep(f.crc, b); f.rdr = b; f.flag = 1; if (f.irqEn) { f.dI = 1; fdsIrq(); }
    } else {
        int b;
        if (f.crcX) { b = f.cw ? f.crc >> 8 : f.crc & 255; f.cw ^= 1; } else { b = f.dat; if (f.crcEn) f.crc = crcStep(f.crc, b); }
        f.lw = b; st[f.pos++] = (u8)b; fdsDirty[fdsSide] = 1; f.flag = 1; if (f.irqEn) { f.dI = 1; fdsIrq(); }
    }
}
static void fdsTick(int c) {
    Fd& f = fd;
    if (f.tEn) { int r = c; while (r > 0 && f.tEn) { if (f.tc == 0) { f.tI = 1; f.tc = f.rl; if (!f.tRep) f.tEn = 0; r--; fdsIrq(); } else { int k = std::min(f.tc, r); f.tc -= k; r -= k; } } }
    if (!fdsIns || f.mOff || !f.scan) return;
    if (f.nr) { f.spin -= c; if (f.spin <= 0) { f.nr = 0; f.eoh = 0; f.dly = FDS_BYTE; } return; }
    f.dly -= c; while (f.dly <= 0) { f.dly += FDS_BYTE; fdsByte(); if (f.nr) break; }
}
static int fdsRd(int a) {
    if (a >= 0xe000) return (size_t)(a - 0xe000) < fdsBios.size() ? fdsBios[a - 0xe000] : 0;
    if (a >= 0x6000) return fdsRam[a - 0x6000];
    Fd& f = fd;
    switch (a) {
        case 0x4030: { int vv = (f.tI ? 1 : 0) | (f.flag ? 0x82 : 0) | (f.mir ? 8 : 0) | ((f.rd && f.crcEn && f.crc) ? 0x10 : 0) | (f.eoh ? 0x40 : 0); f.tI = 0; f.dI = 0; f.flag = 0; fdsIrq(); return vv; }
        case 0x4031: { int vv = f.rdr; f.flag = 0; f.dI = 0; fdsIrq(); return vv; }
        case 0x4032: return (bus & 0xf8) | (fdsIns ? 0 : 1) | ((f.nr || !fdsIns) ? 2 : 0) | (fdsIns ? 0 : 4);
        case 0x4033: return (f.ext & 0x7f) | 0x80;
        case 0x4090: return fsa.vGain | 0x40;
        case 0x4092: return fsa.mGain | 0x40;
    }
    if (a >= 0x4040 && a < 0x4080) return (fsa.wWr ? fsa.wv[a - 0x4040] : fsa.wv[fsa.wAcc >> 18 & 63]) | 0x40;
    return bus;
}
static void faWr(int a, int d) {
    Fsa& x = fsa; if (!(fd.io & 2)) return;
    if (a < 0x4080) { if (x.wWr) x.wv[a - 0x4040] = (u8)(d & 63); return; }
    switch (a) {
        case 0x4080: x.vSpd = d & 63; x.vInc = d >> 6 & 1; x.vOff = d >> 7 & 1; if (x.vOff) x.vGain = d & 63; x.vT = 8 * (x.vSpd + 1) * (x.eSpd + 1); break;
        case 0x4082: x.freq = (x.freq & 0xf00) | d; break;
        case 0x4083: x.freq = (x.freq & 0xff) | (d & 15) << 8; x.eDis = d >> 6 & 1; x.halt = d >> 7 & 1; if (x.halt) x.wAcc = 0; if (x.eDis) { x.vT = 8 * (x.vSpd + 1) * (x.eSpd + 1); x.mT = 8 * (x.mSpd + 1) * (x.eSpd + 1); } break;
        case 0x4084: x.mSpd = d & 63; x.mInc = d >> 6 & 1; x.mOff = d >> 7 & 1; if (x.mOff) x.mGain = d & 63; x.mT = 8 * (x.mSpd + 1) * (x.eSpd + 1); break;
        case 0x4085: x.mCnt = (d & 127) >= 64 ? (d & 127) - 128 : d & 127; break;
        case 0x4086: x.mFreq = (x.mFreq & 0xf00) | d; break;
        case 0x4087: x.mFreq = (x.mFreq & 0xff) | (d & 15) << 8; x.mFC = d >> 6 & 1; x.mHalt = d >> 7 & 1; if (x.mHalt) x.mAcc &= 0x3e000; break;
        case 0x4088: if (x.mHalt) { x.md[x.mAcc >> 13 & 31] = (u8)(d & 7); x.mAcc = (x.mAcc & 0x1fff) | ((x.mAcc >> 13 & 31) + 1 & 31) << 13; } break;
        case 0x4089: x.mVol = d & 3; x.wWr = d >> 7 & 1; break;
        case 0x408a: x.eSpd = d; break;
    }
}
static void fdsWr(int a, int d) {
    if (a >= 0x6000) { if (a < 0xe000) fdsRam[a - 0x6000] = (u8)d; return; }
    Fd& f = fd;
    switch (a) {
        case 0x4020: f.rl = (f.rl & 0xff00) | d; break;
        case 0x4021: f.rl = (f.rl & 0xff) | d << 8; break;
        case 0x4022: if (f.io & 1) { f.tRep = d & 1; f.tEn = d >> 1 & 1; if (f.tEn) f.tc = f.rl; else { f.tI = 0; fdsIrq(); } } break;
        case 0x4023: f.io = d & 3;
            if (!(d & 1)) { f.tEn = 0; f.tI = 0; f.dI = 0; fdsIrq(); f.scan = 0; f.mOff = 1; f.rd = 1; f.mir = 0; vert = 1; f.crcX = 0; f.crcEn = 0; f.irqEn = 0; f.nr = 1; f.gap = 0; }
            break;
        case 0x4024: if (f.io & 1) { f.dat = d; f.flag = 0; f.dI = 0; fdsIrq(); } break;
        case 0x4025: {
            if (!(f.io & 1)) break;
            bool was = f.scan && !f.mOff; int wasCrc = f.crcEn, wasX = f.crcX;
            f.scan = d & 1; f.mOff = d >> 1 & 1; f.rd = d >> 2 & 1; f.mir = d >> 3 & 1; f.crcX = d >> 4 & 1; f.crcEn = d >> 6 & 1; f.irqEn = d >> 7 & 1;
            vert = f.mir ? 0 : 1; f.dI = 0; fdsIrq();
            bool act = f.scan && !f.mOff;
            if (act && !was) { f.nr = 1; f.spin = FDS_SPIN; f.pos = 0; f.gap = 0; f.dly = FDS_BYTE; f.crc = 0; }
            else if (!act) f.nr = 1;
            if (!f.crcEn) { f.gap = 0; f.crc = 0; } else if (!wasCrc) f.crc = (!f.rd && f.lw == 0x80) ? crcStep(0, 0x80) : 0;
            if (f.crcX && !wasX) f.cw = 0;
            break;
        }
        case 0x4026: f.ext = d; break;
    }
    if (a >= 0x4040 && a < 0x4098) faWr(a, d);
}
static void faClock() {
    Fsa& x = fsa;
    if (!(fd.io & 2)) { x.fo = 0; return; }
    if (!x.eDis && !x.halt && x.eSpd) {
        if (!x.vOff && --x.vT <= 0) { x.vT = 8 * (x.vSpd + 1) * (x.eSpd + 1); if (x.vInc) { if (x.vGain < 32) x.vGain++; } else if (x.vGain > 0) x.vGain--; }
        if (!x.mOff && --x.mT <= 0) { x.mT = 8 * (x.mSpd + 1) * (x.eSpd + 1); if (x.mInc) { if (x.mGain < 32) x.mGain++; } else if (x.mGain > 0) x.mGain--; }
    }
    if ((x.c16 = x.c16 + 1 & 15) != 0) return;
    if (!x.mHalt) {
        int old = x.mAcc >> 12; x.mAcc = x.mAcc + x.mFreq & 0x3ffff;
        if (x.mFC || (x.mAcc >> 12) != old) {
            switch (x.md[x.mAcc >> 13 & 31]) { case 1: x.mCnt += 1; break; case 2: x.mCnt += 2; break; case 3: x.mCnt += 4; break; case 4: x.mCnt = 0; break; case 5: x.mCnt -= 4; break; case 6: x.mCnt -= 2; break; case 7: x.mCnt -= 1; break; }
            x.mCnt &= 127; if (x.mCnt >= 64) x.mCnt -= 128;
        }
    }
    if (x.halt) { x.wAcc = 0; }
    else { int tt = x.mCnt * x.mGain; if ((tt & 15) && !(tt & 0x800)) tt += 0x20; tt += 0x400; tt = tt >> 4 & 255; x.wAcc = x.wAcc + (x.freq * tt & 0xfffff) & 0xffffff; }
    if (!x.wWr) x.cur = x.wv[x.wAcc >> 18 & 63];
    x.fo = (x.cur - 32) / 32.0 * (std::min(x.vGain, 32) / 32.0) * FDS_MV[x.mVol] * FDS_AMP;
}
bool fdsIsActive() { return mapper == 20; }
int fdsSideCount() { return (int)fdsRaw.size(); }
std::string fdsSideName(int i) { if (i < 0 || i >= (int)fdsRaw.size()) return "Eject"; const auto& r = fdsRaw[i]; return "Disk " + std::to_string((r[0x16] | 0) + 1) + ", side " + (r[0x15] ? "B" : "A"); }
void fdsChangeSide(int) { fdsIns = 0; fd.nr = 1; }
void fdsInsertNow(int side) { fdsSide = side; fdsIns = 1; fd.pos = 0; fd.gap = 0; fd.nr = 1; fd.spin = FDS_SPIN; }
bool fdsInserted() { return fdsIns != 0; }
int fdsCurrentSide() { return fdsSide; }
std::vector<uint8_t> fdsSaveDisk(bool& lost) {
    lost = false; size_t n = fdsRaw.size(); std::vector<u8> out(16 + 65500 * n, 0); u8 h[5] = {70, 68, 83, 26, (u8)n}; memcpy(out.data(), h, 5);
    for (size_t i = 0; i < n; i++) {
        std::vector<u8> r = fdsRaw[i];
        if (fdsDirty[i]) { std::vector<u8> t; if (fdsDump(fdsSides[i], t)) { r = t; if (fdsLic[i].has) memcpy(&r[fdsLic[i].o], fdsLic[i].orig.data(), 224); } else lost = true; }
        memcpy(&out[16 + 65500 * i], r.data(), 65500);
    }
    return out;
}

} // namespace nes
