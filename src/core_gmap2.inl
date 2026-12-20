// Included by nes_core.cpp (after core_gaudio.inl). Per-mapper logic of the generic engine: slot table rebuild (gUpd), CPU writes (gWr),
// CPU reads (gRd), per-cycle IRQ counters (gCycle), power-on state (gReset) and the loader hook (gSetup).
namespace nes {

static void gUpd3(); static void gWr3(int a, int d); static int gRd3(int a); static void g234(int a, int v); static void gSoftReset();   // mappers added in core_gmap3.inl
static const int G_MMC3CLONES[] = {12, 37, 44, 45, 47, 49, 52, 74, 115, 118, 119, 189, 191, 192, 194, 195, 205, 245, 250};
static bool gIsMmc3Clone() { for (int m : G_MMC3CLONES) if (m == mapper) return true; return false; }
static void gInitSup() {
    static const int L[] = {7, 9, 10, 11, 13, 16, 18, 19, 21, 22, 23, 24, 25, 26, 30, 31, 32, 33, 34, 38, 40, 42, 46, 47, 48, 50, 58, 61, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
        80, 82, 85, 86, 87, 88, 89, 92, 93, 94, 95, 96, 97, 107, 112, 113, 118, 119, 133, 140, 144, 145, 146, 148, 152, 153, 154, 158, 159, 177, 180, 184, 185, 189, 192, 194, 195, 200, 201, 202, 203,
        206, 207, 210, 212, 225, 226, 229, 232, 240, 241, 242, 250, 255,
        12, 28, 29, 39, 41, 44, 45, 52, 59, 81, 91, 115, 117, 143, 149, 156, 171, 191, 193, 205, 216, 227, 228, 231, 245, 246,
        6, 8, 15, 17, 49, 60, 108, 111, 125, 179, 188, 214, 230, 233, 234, 244,
        36, 37, 43, 57, 62, 99, 142, 190};
    for (int m : L) gSup[m] = true;
}

// ---- MMC3 look-alikes: the hand-ported MMC3 registers (R[], bsel, mlat...) with outer banks / RAM windows on top --------------
static void gm3Upd() {
    Gs& g = gs; int n8 = gnp(), s = bsel >> 6 & 1, inv = bsel >> 7 & 1;
    int pm = 0xff, pbase = 0, cm = 0xff, cbase = 0, cx = 0, nm = -1;   // PRG AND/OR, CHR AND/OR, CHR extra (mapper 12), mapper-45 CHR mask
    switch (mapper) {
    case 47: { int blk = g.r[0] & 1; pm = 0xf; pbase = blk << 4; cm = 0x7f; cbase = blk << 7; break; }
    case 44: { int blk = g.r[0] & 7; if (blk == 7) blk = 6; pm = blk == 6 ? 0x1f : 0x0f; pbase = blk << 4; cm = blk == 6 ? 0xff : 0x7f; cbase = blk << 7; break; }
    case 45: pm = (g.r[3] & 0x3f) ^ 0x3f; pbase = g.r[1]; { int r2 = g.r[2]; nm = r2 & 8 ? (1 << ((r2 & 7) + 1)) - 1 : r2 ? 0 : 0xff; } cm = nm; cbase = g.r[0] | (g.r[2] & 0xf0) << 4; break;
    case 52: { int r0 = g.r[0]; pm = 0x1f ^ ((r0 & 8) << 1); pbase = ((r0 & 6) | ((r0 >> 3) & r0 & 1)) << 4;
               cm = 0xff ^ ((r0 & 0x40) << 1); cbase = (((r0 >> 3) & 4) | ((r0 >> 1) & 2) | ((r0 >> 6) & (r0 >> 4) & 1)) << 7; break; }
    case 205: { int blk = g.r[0] & 3; pm = blk & 2 ? 0x0f : 0x1f; pbase = blk << 4; cm = blk & 2 ? 0x7f : 0xff; cbase = blk << 7; break; }
    case 115: cbase = (g.r[1] & 1) << 8; break;
    case 49: pm = 0x0f; pbase = (g.r[0] & 0xc0) >> 2; cm = 0x7f; cbase = (g.r[0] & 0xc0) << 1; break;
    case 245: pm = 0x3f; pbase = (R[0] & 2) << 5; break;
    case 191: cm = 0x7f; break;
    case 37: cm = 0x7f; cbase = (g.r[0] >> 2 & 1) << 7; break;
    case 118: cm = 0x7f; break;
    case 119: cm = 0x3f; break;
    }
    int q37 = g.r[0] & 7;
    auto pb = [&](int b) {
        if (mapper == 37) { int q01 = (q37 & 1) && (q37 >> 1 & 1), q2 = q37 >> 2 & 1; return (b & 7) | ((q01 | (q2 & (b >> 3 & 1))) << 3) | (q2 << 4); }
        return (b & pm) | pbase; };
    int b6 = pb(R[6] & 0x3f), b7 = pb(R[7] & 0x3f), m2 = pb(n8 - 2), lst = pb(n8 - 1);
    if (!s) { gp8(0, b6); gp8(2, m2); } else { gp8(0, m2); gp8(2, b6); }
    gp8(1, b7); gp8(3, lst);
    int rb[8] = {R[0] & 0xfe, R[0] | 1, R[1] & 0xfe, R[1] | 1, R[2], R[3], R[4], R[5]};
    for (int i = 0; i < 8; i++) {
        int raw = rb[i ^ (inv ? 4 : 0)], b = (raw & cm) | cbase, rk = -1;
        if (mapper == 119 && (raw & 0x40)) rk = raw & 7;
        else if (mapper == 74 && (raw == 8 || raw == 9)) rk = raw - 8;
        else if (mapper == 192 && raw >= 8 && raw <= 11) rk = raw - 8;
        else if (mapper == 194 && raw < 2) rk = raw;
        else if (mapper == 195 && raw < 4) rk = raw;
        else if (mapper == 191 && (raw & 0x80)) rk = raw & 1;
        if (mapper == 12) b |= ((i < 4 ? g.r[20] & 1 : g.r[20] >> 4 & 1) ? 0x100 : 0);
        if (rk >= 0 && gCramBase >= 0 && gCramKB) g.c[i] = gCramBase + ((rk % gCramKB) << 10); else g.c[i] = C1(b);
        if (mapper == 118 && i < 4) g.n[i] = -(1 + (raw >> 7 & 1));
    }
    if (mapper == 189) gp32(g.r[20]);
    if (mapper == 49 && !(g.r[0] & 1)) gp32((g.r[0] >> 4 & 3) + (g.r[0] >> 6 & 3) * 4);
    if (mapper == 115 && (g.r[0] & 0x80)) { if (g.r[0] & 0x20) gp32((g.r[0] & 15) >> 1); else { gp16(0, g.r[0] & 15); gp16(2, g.r[0] & 15); } }
}
static void gm3Wr(int a, int d) {
    Gs& g = gs;
    if (mapper == 47 && a >= 0x6000 && a < 0x8000) { g.r[0] = d & 1; gm3Upd(); return; }
    if (mapper == 189 && a >= 0x4120 && a < 0x8000) { g.r[20] = (d | d >> 4) & 15; gm3Upd(); return; }
    if (mapper == 12 && a >= 0x4100 && a < 0x6000 && (a & 0x4100) == 0x4100) { g.r[20] = d & 0x11; gm3Upd(); return; }
    if (a >= 0x6000 && a < 0x8000) {
        if (mapper == 45) { if (!(g.r[3] & 0x40)) { g.r[g.r[4]] = d; g.r[4] = (g.r[4] + 1) & 3; } gm3Upd(); return; }
        if (mapper == 52) { if (!g.r[1]) { g.r[0] = d; g.r[1] = d & 0x80 ? 1 : 0; } gm3Upd(); return; }
        if (mapper == 115) { if (!(a & 1)) g.r[0] = d; else g.r[1] = d; gm3Upd(); return; }
        if (mapper == 205) { g.r[0] = d & 3; gm3Upd(); return; }
        if (mapper == 49) { g.r[0] = d; gm3Upd(); return; }
        if (mapper == 37) { g.r[0] = d & 7; gm3Upd(); return; }
    }
    if (mapper == 44 && a >= 0x8000 && (a & 0xe001) == 0xa001) { g.r[0] = d & 7; }
    if (a < 0x8000) return;
    if (mapper == 250) { int a2 = (a & 0xe000) | (a >> 10 & 1); d = a & 255; a = a2; }
    mmcW(a, d);
    if (!gHdrFour && mapper != 118) gmir(vert ? 0 : 1);
    gm3Upd();
}

// ---- slot rebuild --------------------------------------------------------------------------------------------
static bool gLineCalc() { return gIsMmc3Clone() || mapper == 48 || (mapper == 91 && gSub != 1) || mapper == 117 || ((mapper == 64 || mapper == 158) && !(gs.irqCtl & 1)); }
static void gUpd() {
    Gs& g = gs; int* r = g.r;
    g.p6 = -1; gp32(0); gc8(0);
    switch (mapper) {
    case 7: gp32(r[0] & 15); gmir(2 + (r[0] >> 4 & 1)); break;
    case 34: gp32(r[0]); if (!chrRam) { gc4(0, r[1]); gc4(4, r[2]); } break;
    case 11: case 144: gp32(r[0] & 3); gc8(r[0] >> 4 & 15); break;
    case 13: gc4(0, 0); gc4(4, r[0] & 3); break;
    case 66: gp32(r[0] >> 4 & 3); gc8(r[0] & 3); break;
    case 38: gp32(r[0] & 3); gc8(r[0] >> 2 & 3); break;
    case 140: gp32(r[0] >> 4 & 3); gc8(r[0] & 15); break;
    case 86: gp32(r[0] >> 4 & 3); gc8((r[0] & 3) | (r[0] >> 4 & 4)); break;
    case 87: gc8((r[0] & 1) << 1 | (r[0] >> 1 & 1)); break;
    case 79: case 146: case 148: gp32(r[0] >> 3 & 1); gc8(r[0] & 7); break;
    case 113: gp32(r[0] >> 3 & 7); gc8((r[0] & 7) | (r[0] >> 3 & 8)); gmir(r[0] & 0x80 ? 0 : 1); break;
    case 133: gp32(r[0] >> 2 & 1); gc8(r[0] & 3); break;
    case 145: gc8(r[0] >> 7 & 1); break;
    case 107: gp32(r[0] >> 1); gc8(r[0]); break;
    case 70: gp16(0, r[0] >> 4 & 15); gp16(2, -1); gc8(r[0] & 15); break;
    case 152: gp16(0, r[0] >> 4 & 7); gp16(2, -1); gc8(r[0] & 15); gmir(2 + (r[0] >> 7 & 1)); break;
    case 78: gp16(0, r[0] & 7); gp16(2, -1); gc8(r[0] >> 4 & 15); gmir(gSub == 1 ? 2 + (r[0] >> 3 & 1) : (r[0] & 8 ? 0 : 1)); break;
    case 89: gp16(0, r[0] >> 4 & 7); gp16(2, -1); gc8((r[0] & 7) | (r[0] >> 4 & 8)); gmir(2 + (r[0] >> 3 & 1)); break;
    case 93: gp16(0, r[0] >> 4 & 7); gp16(2, -1); break;
    case 94: gp16(0, r[0] >> 2 & 7); gp16(2, -1); break;
    case 97: { static const int M[4] = {2, 1, 0, 3}; gp16(0, -1); gp16(2, r[0] & 15); gmir(M[r[0] >> 6 & 3]); break; }
    case 180: gp16(0, 0); gp16(2, r[0] & 7); break;
    case 71: gp16(0, r[0]); gp16(2, -1); if (gSub == 1) gmir(2 + (r[1] >> 4 & 1)); break;
    case 72: gp16(0, r[1]); gp16(2, -1); gc8(r[2]); break;
    case 92: gp16(0, 0); gp16(2, r[1]); gc8(r[2]); break;
    case 184: gc4(0, r[0] & 7); gc4(4, 4 | (r[0] >> 4 & 3)); break;
    case 185: if (!r[1]) for (int i = 0; i < 8; i++) g.c[i] = -1; break;
    case 46: gp32((r[0] & 15) << 1 | (r[1] & 1)); gc8((r[0] >> 4 & 15) << 3 | (r[1] >> 4 & 7)); break;
    case 30: gp16(0, r[0] & 31); gp16(2, -1); gc8(r[0] >> 5 & 3); if (gHdrFour) gmir(2 + (r[0] >> 7 & 1)); break;
    case 31: for (int i = 0; i < 8; i++) gp4(i, r[i]); break;
    case 77: gp32(r[0] & 15); gc2(0, r[0] >> 4 & 15); for (int i = 2; i < 8; i++) g.c[i] = gCramBase + ((i - 2) << 10); gmir(4); break;
    case 96: gp32(r[0] & 3); gc4(0, (r[0] & 4) | (r[1] & 3)); gc4(4, (r[0] & 4) | 3); break;
    case 232: gp16(0, (r[0] & 3) << 2 | (r[1] & 3)); gp16(2, (r[0] & 3) << 2 | 3); break;
    case 241: gp32(r[0]); break;
    case 240: gp32(r[0] >> 4); gc8(r[0] & 15); break;
    case 177: gp32(r[0] & 31); gmir(r[0] & 0x20 ? 1 : 0); break;
    case 203: gp16(0, r[1] >> 2); gp16(2, r[1] >> 2); gc8(r[1] & 3); break;
    case 226: {
        int p = (r[0] & 31) | (r[0] >> 2 & 0x20) | (r[1] & 1) << 6;
        if (r[0] & 0x20) { gp16(0, p); gp16(2, p); } else gp32(p >> 1);
        gmir(r[0] & 0x40 ? 0 : 1); break; }
    // -- address-latch multicarts (r[0] = address of the write, r[1] = data) --
    case 58: { int a = r[0], b = a & 7; if (a & 0x40) { gp16(0, b); gp16(2, b); } else { gp16(0, b & 6); gp16(2, b & 6 | 1); } gc8(a >> 3 & 7); gmir(a & 0x80 ? 1 : 0); break; }
    case 61: { int a = r[0]; if (a & 0x10) { int p = (a & 15) << 1 | (a >> 5 & 1); gp16(0, p); gp16(2, p); } else gp32(a & 15); gmir(a & 0x80 ? 1 : 0); break; }
    case 200: { int b = r[0] & 7; gp16(0, b); gp16(2, b); gc8(b); gmir(r[0] & 8 ? 1 : 0); break; }
    case 201: gp32(r[0] & 255); gc8(r[0] & 255); break;
    case 202: { int a = r[0], b = a >> 1 & 7; if ((a & 9) == 9) gp32(b >> 1); else { gp16(0, b); gp16(2, b); } gc8(b); gmir(a & 1 ? 1 : 0); break; }
    case 212: { int a = r[0]; gc8(a & 7); if (a & 0x4000) gp32(a >> 1 & 3); else { gp16(0, a & 7); gp16(2, a & 7); } gmir(a & 8 ? 1 : 0); break; }
    case 225: case 255: {
        int a = r[0], hi = a >> 14 & 1, ch = (a & 63) | hi << 6, p = (a >> 6 & 63) | hi << 6;
        if (a & 0x1000) { gp16(0, p); gp16(2, p); } else gp32(p >> 1);
        gc8(ch); gmir(a & 0x2000 ? 1 : 0); break; }
    case 229: { int a = r[0]; if ((a & 0x1e) == 0) gp32(0); else { gp16(0, a & 31); gp16(2, a & 31); } gc8(a & 255); gmir(a & 0x20 ? 1 : 0); break; }
    case 242: gp32(r[0] >> 3 & 15); gmir(r[0] & 2 ? 1 : 0); break;
    // -- Konami / Namco / Sunsoft / Taito / Irem / Jaleco / Bandai ASICs --
    case 9: case 10:
        if (mapper == 9) { gp8(0, r[0] & 15); gp8(1, -3); gp8(2, -2); gp8(3, -1); } else { gp16(0, r[0] & 15); gp16(2, -1); }
        gc4(0, g.lat[0] ? r[2] : r[1]); gc4(4, g.lat[1] ? r[4] : r[3]); gmir(r[5] & 1); break;
    case 16: case 159: gp16(0, r[8] & 15); gp16(2, -1); for (int i = 0; i < 8; i++) gc1(i, r[i]); gmir(r[9] & 3); break;
    case 153: { int o = (r[0] & 1) << 4; gp16(0, (r[8] & 15) | o); gp16(2, 15 | o); gmir(r[9] & 3); break; }
    case 18:
        gp8(0, r[0]); gp8(1, r[1]); gp8(2, r[2]); gp8(3, -1); for (int i = 0; i < 8; i++) gc1(i, r[3 + i]);
        { static const int M[4] = {1, 0, 2, 3}; gmir(M[r[11] & 3]); } break;
    case 19: case 210:
        gp8(0, r[0] & 0x3f); gp8(1, r[1] & 0x3f); gp8(2, r[2] & 0x3f); gp8(3, -1);
        for (int i = 0; i < 8; i++) {
            int b = r[3 + i]; bool ram = mapper == 19 && b >= 0xe0 && !(i < 4 ? (r[15] & 0x40) : (r[15] & 0x80));
            g.c[i] = ram ? -2 - (b & 1) : C1(b);
        }
        if (mapper == 19) for (int i = 0; i < 4; i++) { int b = r[11 + i]; g.n[i] = b >= 0xe0 ? -(1 + (b & 1)) : C1(b); }
        else if (gSub == 2) { static const int M[4] = {2, 0, 3, 1}; gmir(M[r[11] & 3]); }
        break;
    case 21: case 22: case 23: case 25: {
        bool v2 = mapper == 22 || (gSub == 3 && (mapper == 23 || mapper == 25)); int sw = r[19] & 2;
        gp8(0, sw ? -2 : r[0] & 31); gp8(1, r[1] & 31); gp8(2, sw ? r[0] & 31 : -2); gp8(3, -1);
        for (int k = 0; k < 8; k++) {
            int b = (r[2 + 2 * k] & 15) | (r[3 + 2 * k] & 31) << 4; if (mapper == 22) b >>= 1; gc1(k, b);
            if (gCramBase >= 0 && ((gOrig == 252 && (b == 6 || b == 7)) || (gOrig == 253 && (b == 4 || b == 5)))) g.c[k] = gCramBase + ((b & 1) << 10);
        }
        if (gOrig == 183) g.p6 = P4((r[20] & 15) * 2);
        gmir(v2 ? r[18] & 1 : r[18] & 3); break; }
    case 24: case 26: {
        gp16(0, r[0] & 15); gp8(2, r[1] & 31); gp8(3, -1); int cm = r[10] & 3;
        if (cm == 0) for (int i = 0; i < 8; i++) gc1(i, r[2 + i]);
        else if (cm == 1) for (int i = 0; i < 4; i++) gc2(i * 2, r[2 + i] >> 1);
        else { gc2(0, r[2] >> 1); gc2(2, r[3] >> 1); for (int i = 4; i < 8; i++) gc1(i, r[2 + i]); }
        gmir(r[10] >> 2 & 3); break; }
    case 85:
        gp8(0, r[0] & 63); gp8(1, r[1] & 63); gp8(2, r[2] & 63); gp8(3, -1); for (int i = 0; i < 8; i++) gc1(i, r[3 + i]);
        gmir(r[11] & 3); g.wen = r[11] >> 7 & 1; break;
    case 32:
        if (!(r[2] & 1)) { gp8(0, r[0] & 31); gp8(2, -2); } else { gp8(0, -2); gp8(2, r[0] & 31); }
        gp8(1, r[1] & 31); gp8(3, -1); for (int i = 0; i < 8; i++) gc1(i, r[4 + i]); if (gSub != 1) gmir(r[3] & 1 ? 1 : 0); break;
    case 33: case 48:
        gp8(0, r[0]); gp8(1, r[1]); gp8(2, -2); gp8(3, -1); gc2(0, r[2]); gc2(2, r[3]); for (int i = 0; i < 4; i++) gc1(4 + i, r[4 + i]);
        gmir(r[8] ? 1 : 0); break;
    case 64: case 158: {
        int cb = r[16], pmd = cb >> 6 & 1, ck = cb >> 5 & 1, inv = cb >> 7 & 1;
        gp8(0, (pmd ? r[15] : r[6]) & 63); gp8(1, (pmd ? r[6] : r[7]) & 63); gp8(2, (pmd ? r[7] : r[15]) & 63); gp8(3, -1);
        int sl[8]; if (!ck) { sl[0] = r[0] & ~1; sl[1] = r[0] | 1; sl[2] = r[1] & ~1; sl[3] = r[1] | 1; } else { sl[0] = r[0]; sl[1] = r[8]; sl[2] = r[1]; sl[3] = r[9]; }
        sl[4] = r[2]; sl[5] = r[3]; sl[6] = r[4]; sl[7] = r[5];
        for (int i = 0; i < 8; i++) { int b = sl[i ^ (inv ? 4 : 0)]; gc1(i, mapper == 158 ? b & 127 : b); if (mapper == 158 && i < 4) g.n[i] = -(1 + (b >> 7 & 1)); }
        if (mapper == 64) gmir(r[17] & 1 ? 1 : 0);
        break; }
    case 65: gp8(0, r[0]); gp8(1, r[1]); gp8(2, r[2]); gp8(3, -1); for (int i = 0; i < 8; i++) gc1(i, r[3 + i]); gmir(r[11] & 0x80 ? 1 : 0); break;
    case 67: gp16(0, r[0]); gp16(2, -1); for (int i = 0; i < 4; i++) gc2(i * 2, r[1 + i]); gmir(r[5] & 3); break;
    case 68: {
        gp16(0, r[0] & 15); gp16(2, -1); for (int i = 0; i < 4; i++) gc2(i * 2, r[1 + i]);
        if (r[6] & 0x10) {
            int A = C1(0x80 | r[7]), B = C1(0x80 | r[8]), m = r[6] & 3;
            if (m == 0) { g.n[0] = A; g.n[1] = B; g.n[2] = A; g.n[3] = B; } else if (m == 1) { g.n[0] = A; g.n[1] = A; g.n[2] = B; g.n[3] = B; }
            else for (int i = 0; i < 4; i++) g.n[i] = m == 2 ? A : B;
        } else gmir(r[6] & 3);
        break; }
    case 69: {
        gp8(0, r[9]); gp8(1, r[10]); gp8(2, r[11]); gp8(3, -1); for (int i = 0; i < 8; i++) gc1(i, r[i]);
        int v = r[8]; if (v & 0x40) { g.p6 = -1; g.wen = v >> 7 & 1; } else { g.p6 = P4((v & 63) * 2); }
        gmir(r[12] & 3); break; }
    case 73: gp16(0, r[0] & 7); gp16(2, -1); break;
    case 75: {
        gp8(0, r[0]); gp8(1, r[1]); gp8(2, r[2]); gp8(3, -1);
        gc4(0, r[4] | (r[3] & 2) << 3); gc4(4, r[5] | (r[3] & 4) << 2); if (!gHdrFour) gmir(r[3] & 1 ? 1 : 0); break; }
    case 76: gp8(0, r[6] & 63); gp8(1, r[7] & 63); gp8(2, -2); gp8(3, -1); for (int i = 0; i < 4; i++) gc2(i * 2, r[2 + i]); break;
    case 88: case 154: case 206: case 95: {
        gp8(0, r[6] & 63); gp8(1, r[7] & 63); gp8(2, -2); gp8(3, -1);
        int m = mapper == 95 ? 0x1f : 0x3f, o = (mapper == 88 || mapper == 154) ? 0x40 : 0;
        gc2(0, (r[0] & m & ~1) >> 1); gc2(2, (r[1] & m & ~1) >> 1);
        for (int i = 0; i < 4; i++) gc1(4 + i, (r[2 + i] & m) | o);
        if (mapper == 95) { g.n[0] = g.n[1] = -(1 + (r[0] >> 5 & 1)); g.n[2] = g.n[3] = -(1 + (r[1] >> 5 & 1)); }
        else if (mapper == 154) gmir(2 + (r[9] >> 6 & 1));
        break; }
    case 80: case 207: case 82: {
        if (mapper == 82) {
            int inv = r[6] >> 1 & 1;
            if (!inv) { gc2(0, r[0] >> 1); gc2(2, r[1] >> 1); for (int i = 0; i < 4; i++) gc1(4 + i, r[2 + i]); }
            else { for (int i = 0; i < 4; i++) gc1(i, r[2 + i]); gc2(4, r[0] >> 1); gc2(6, r[1] >> 1); }
            gp8(0, r[10] >> 2); gp8(1, r[11] >> 2); gp8(2, r[12] >> 2); gp8(3, -1); gmir(r[6] & 1 ? 0 : 1);
        } else {
            gc2(0, (r[0] & 0x7f) >> 1); gc2(2, (r[1] & 0x7f) >> 1); for (int i = 0; i < 4; i++) gc1(4 + i, r[2 + i]);
            gp8(0, r[10]); gp8(1, r[12]); gp8(2, r[14]); gp8(3, -1);
            if (mapper == 80) gmir(r[6] & 1 ? 0 : 1); else { g.n[0] = g.n[1] = -(1 + (r[0] >> 7 & 1)); g.n[2] = g.n[3] = -(1 + (r[1] >> 7 & 1)); }
        }
        break; }
    case 112: gp8(0, r[0]); gp8(1, r[1]); gp8(2, -2); gp8(3, -1); gc2(0, r[2] >> 1); gc2(2, r[3] >> 1); for (int i = 0; i < 4; i++) gc1(4 + i, r[4 + i]); gmir(r[8] & 1 ? 1 : 0); break;
    case 40: g.p6 = P4(12); gp8(0, 4); gp8(1, 5); gp8(2, r[0] & 7); gp8(3, 7); break;
    case 42: g.p6 = P4((r[0] & 15) * 2); gp8(0, -4); gp8(1, -3); gp8(2, -2); gp8(3, -1); gmir(r[1] & 8 ? 1 : 0); break;
    case 50: g.p6 = P4(30); gp8(0, 8); gp8(1, 9); gp8(2, (r[0] & 1) << 2 | (r[0] & 6) >> 1 | (r[0] & 8)); gp8(3, 11); break;
    default:
        if (gIsMmc3Clone()) gm3Upd(); else gUpd3();
        break;
    }
    // which mappers clock their IRQ from the PPU scanline (reusing the MMC3 machinery)
    gLine = gLineCalc();
}

// ---- reads -------------------------------------------------------------------------------------------------------
static int gPeek(int a) {
    if (a >= 0x8000) { int o = gs.p[a >> 12 & 7]; return o < 0 ? 0 : PRG(o + (a & 0xfff)); }
    if (a >= 0x6000) { if (gs.p6 >= 0) return PRG(gs.p6 + (a & 0x1fff)); size_t i = (size_t)gs.wb * 8192 + (a - 0x6000); return i < sram.size() ? sram[i] : 0; }
    return 0;
}
static int gRd(int a) {
    Gs& g = gs;
    if (a >= 0x8000) { int o = g.p[a >> 12 & 7]; int v = o < 0 ? bus : PRG(o + (a & 0xfff)); if (mapper == 234 && a >= 0xff80) g234(a, v); return v; }
    if (a >= 0x6000) {
        if (g.p6 >= 0) return PRG(g.p6 + (a & 0x1fff));
        if (mapper == 16 || mapper == 159) return (bus & 0xef) | g.ee[4] << 4;
        if (!g.wen) return bus;
        size_t i = (size_t)g.wb * 8192 + (a - 0x6000); return i < sram.size() ? sram[i] : 0;
    }
    { int v3 = gRd3(a); if (v3 >= 0) return v3; }
    if (mapper == 19) {
        if (a >= 0x4800 && a < 0x5000) { int v = g.iram[g.sa & 0x7f]; if (g.sai) g.sa = (g.sa + 1) & 0x7f; return v; }
        if (a >= 0x5000 && a < 0x5800) return g.irqCnt & 255;
        if (a >= 0x5800 && a < 0x6000) return (g.irqCnt >> 8 & 0x7f) | g.irqEn << 7;
    }
    if ((mapper == 225 || mapper == 255) && a >= 0x5800) return g.r[8 + (a & 3)] & 15;
    return bus;
}

// ---- writes ------------------------------------------------------------------------------------------------------
static void gVrcClk() { Gs& g = gs; if (g.irqCnt == 0xff) { g.irqCnt = g.irqLat; irq = 1; } else g.irqCnt++; }
static void gVrcIrqW(int lo, int d) {        // shared VRC4 / VRC6 / VRC7 IRQ registers: 0 latch, 1 control, 2 acknowledge
    Gs& g = gs;
    if (lo == 0) g.irqLat = d;
    else if (lo == 1) { g.irqCtl = d & 7; irq = 0; if (d & 2) { g.irqCnt = g.irqLat; g.irqPre = 341; } }
    else { irq = 0; g.irqCtl = (g.irqCtl & ~2) | (g.irqCtl & 1) << 1; }
}
static int gVrcAddr(int a) {
    int b0, b1;
    if (mapper == 21) { if (gSub == 1) { b0 = a >> 1 & 1; b1 = a >> 2 & 1; } else if (gSub == 2) { b0 = a >> 6 & 1; b1 = a >> 7 & 1; } else { b0 = (a >> 1 & 1) | (a >> 6 & 1); b1 = (a >> 2 & 1) | (a >> 7 & 1); } }
    else if (mapper == 22) { b0 = a >> 1 & 1; b1 = a & 1; }
    else if (mapper == 23) { if (gSub == 1 || gSub == 3) { b0 = a & 1; b1 = a >> 1 & 1; } else if (gSub == 2) { b0 = a >> 2 & 1; b1 = a >> 3 & 1; } else { b0 = (a & 1) | (a >> 2 & 1); b1 = (a >> 1 & 1) | (a >> 3 & 1); } }
    else { if (gSub == 1 || gSub == 3) { b0 = a >> 1 & 1; b1 = a & 1; } else if (gSub == 2) { b0 = a >> 3 & 1; b1 = a >> 2 & 1; } else { b0 = (a >> 1 & 1) | (a >> 3 & 1); b1 = (a & 1) | (a >> 2 & 1); } }
    return (a & 0xf000) | b1 << 1 | b0;
}
static void gWr(int a, int d) {
    Gs& g = gs; int* r = g.r; d &= 255; bool hi = a >= 0x8000;
    switch (mapper) {
    case 7: case 11: case 13: case 66: case 70: case 78: case 89: case 93: case 94: case 97: case 107: case 144: case 148: case 152: case 177: case 180: case 241: case 30: case 77:
        if (hi) { r[0] = d; gUpd(); } break;
    case 34: if (a >= 0x7ffd && a <= 0x7fff) { r[a - 0x7ffd] = d; gUpd(); } else if (hi && chrRam) { r[0] = d; gUpd(); } break;
    case 96: if (hi) { r[0] = d; gUpd(); } break;
    case 38: if (a >= 0x7000 && a < 0x8000) { r[0] = d; gUpd(); } break;
    case 86: if (a >= 0x6000 && a < 0x7000) { r[0] = d; gUpd(); } break;
    case 87: case 140: case 184: if (a >= 0x6000 && a < 0x8000) { r[0] = d; gUpd(); } break;
    case 79: case 113: case 133: case 145: case 146: if ((a & 0xe100) == 0x4100) { r[0] = d; gUpd(); } break;
    case 240: if (a >= 0x4020 && a < 0x6000) { r[0] = d; gUpd(); } break;
    case 185: if (hi) { int e; if (gSub >= 4 && gSub <= 7) e = (d & 3) == gSub - 4; else e = (d & 15) != 0 && d != 0x13; r[1] = e; gUpd(); } break;
    case 72: case 92: if (hi) { int pv = r[3]; if ((d & 0x80) && !(pv & 0x80)) r[1] = d & 15; if ((d & 0x40) && !(pv & 0x40)) r[2] = d & 15; r[3] = d; gUpd(); } break;
    case 46: if (a >= 0x6000 && a < 0x8000) { r[0] = d; gUpd(); } else if (hi) { r[1] = d; gUpd(); } break;
    case 31: if (a >= 0x5ff8 && a <= 0x5fff) { r[a & 7] = d; gUpd(); } break;
    case 71: if (a >= 0xc000) { r[0] = d; gUpd(); } else if (a >= 0x9000 && a < 0xa000) { r[1] = d; gUpd(); } break;
    case 232: if (a >= 0xc000) { r[1] = d & 3; gUpd(); } else if (hi) { r[0] = d >> 3 & 3; gUpd(); } break;
    case 203: if (hi) { r[1] = d; gUpd(); } break;
    case 226: if (hi) { r[a & 1] = d; gUpd(); } break;
    case 58: case 61: case 200: case 201: case 202: case 212: case 229: case 242: if (hi) { r[0] = a; r[1] = d; gUpd(); } break;
    case 225: case 255:
        if (hi) { r[0] = a; gUpd(); } else if (a >= 0x5800 && a < 0x6000) r[8 + (a & 3)] = d & 15;
        break;
    case 9: case 10:
        if (hi) { switch (a & 0xf000) { case 0xa000: r[0] = d & 15; break; case 0xb000: r[1] = d & 31; break; case 0xc000: r[2] = d & 31; break; case 0xd000: r[3] = d & 31; break; case 0xe000: r[4] = d & 31; break; case 0xf000: r[5] = d & 1; break; } gUpd(); }
        break;
    case 16: case 153: case 159: {
        bool lo = a >= 0x6000 && a < 0x8000;
        if (!(lo || hi)) break;
        if (mapper == 153 && lo) break;
        if (mapper == 16 && ((gSub == 4 && hi) || (gSub == 5 && lo))) break;
        bool fcg = lo; int reg = a & 15;
        if (reg < 8) r[reg] = d; else switch (reg) {
            case 8: r[8] = d; break; case 9: r[9] = d; break;
            case 10: g.irqEn = d & 1; irq = 0; if (!fcg) g.irqCnt = g.irqLat; break;
            case 11: if (fcg) g.irqCnt = (g.irqCnt & 0xff00) | d; else g.irqLat = (g.irqLat & 0xff00) | d; break;
            case 12: if (fcg) g.irqCnt = (g.irqCnt & 0xff) | d << 8; else g.irqLat = (g.irqLat & 0xff) | d << 8; break;
            case 13: if (mapper != 153) eeUpd(d >> 5 & 1, d >> 6 & 1); break;
        }
        gUpd(); break; }
    case 18:
        if (hi) {
            int lo = a & 3; auto nib = [&](int& x, int h, int v) { x = h ? (x & 15) | (v & 15) << 4 : (x & 0xf0) | (v & 15); };
            switch (a & 0xf000) {
                case 0x8000: nib(r[lo >> 1], lo & 1, d); break;
                case 0x9000: if (lo < 2) nib(r[2], lo & 1, d); break;
                case 0xa000: case 0xb000: case 0xc000: case 0xd000: nib(r[3 + ((a >> 12) - 10) * 2 + (lo >> 1)], lo & 1, d); break;
                case 0xe000: g.irqLat = (g.irqLat & ~(15 << (lo * 4))) | (d & 15) << (lo * 4); break;
                case 0xf000:
                    if (lo == 0) { g.irqCnt = g.irqLat; irq = 0; }
                    else if (lo == 1) { irq = 0; g.irqEn = d & 1; g.irqCtl = d & 8 ? 0xf : d & 4 ? 0xff : d & 2 ? 0xfff : 0; }
                    else if (lo == 2) r[11] = d & 3;
                    break;
            }
            gUpd();
        }
        break;
    case 19: case 210:
        if (mapper == 19 && a >= 0x4800 && a < 0x5000) { g.iram[g.sa & 0x7f] = (u8)d; if (g.sai) g.sa = (g.sa + 1) & 0x7f; break; }
        if (mapper == 19 && a >= 0x5000 && a < 0x6000) { if (a < 0x5800) g.irqCnt = (g.irqCnt & 0x7f00) | d; else { g.irqCnt = (g.irqCnt & 255) | (d & 0x7f) << 8; g.irqEn = d >> 7; } irq = 0; break; }
        if (hi) {
            int k = (a - 0x8000) >> 11;
            if (k < 8) r[3 + k] = d; else if (k < 12) { if (mapper == 19) r[11 + k - 8] = d; }
            else if (k == 12) { r[0] = d; if (mapper == 210 && gSub == 2) r[11] = d >> 6; }
            else if (k == 13) { r[1] = d; r[15] = d; }
            else if (k == 14) r[2] = d;
            else if (mapper == 19) { g.sa = d & 0x7f; g.sai = d >> 7; }
            gUpd();
        }
        break;
    case 21: case 22: case 23: case 25:
        if (gOrig == 183 && a >= 0x6000 && a < 0x8000) { r[20] = a & 15; gUpd(); }
        if (hi) {
            int ra = gVrcAddr(a), lo = ra & 3;
            switch (ra & 0xf000) {
                case 0x8000: r[0] = d & 31; break; case 0xa000: r[1] = d & 31; break;
                case 0x9000: if (!(lo & 2)) r[18] = d & 3; else r[19] = d & 3; break;
                case 0xb000: case 0xc000: case 0xd000: case 0xe000: { int k = ((ra >> 12) - 11) * 2 + (lo >> 1); if (lo & 1) r[3 + 2 * k] = d & 31; else r[2 + 2 * k] = d & 15; break; }
                case 0xf000: if (lo == 0) gVrcIrqW(0, (g.irqLat & 0xf0) | (d & 15)); else if (lo == 1) gVrcIrqW(0, (g.irqLat & 15) | (d & 15) << 4); else gVrcIrqW(lo == 2 ? 1 : 2, d); break;
            }
            gUpd();
        }
        break;
    case 24: case 26:
        if (hi) {
            int lo = mapper == 26 ? (a & 1) << 1 | (a >> 1 & 1) : a & 3;
            switch (a & 0xf000) {
                case 0x8000: r[0] = d & 15; break; case 0xc000: r[1] = d & 31; break;
                case 0x9000: if (lo < 3) v6Write(lo, 0, d); else { g.v6.halt = d & 1; g.v6.shift = d & 4 ? 2 : d & 2 ? 1 : 0; } break;
                case 0xa000: if (lo < 3) v6Write(lo, 1, d); break;
                case 0xb000: if (lo < 3) v6Write(lo, 2, d); else r[10] = d; break;
                case 0xd000: r[2 + lo] = d; break; case 0xe000: r[6 + lo] = d; break;
                case 0xf000: if (lo < 3) gVrcIrqW(lo, d); break;
            }
            gUpd();
        }
        break;
    case 85:
        if (hi) {
            int h = a & 0xf000; bool odd = (a & 0x38) != 0;
            switch (h) {
                case 0x8000: r[odd ? 1 : 0] = d & 63; break;
                case 0x9000: if (!odd) r[2] = d & 63; else if (a & 0x20) v7Write(g.v7.sel, d); else g.v7.sel = d & 63; break;
                case 0xa000: r[3 + odd] = d; break; case 0xb000: r[5 + odd] = d; break; case 0xc000: r[7 + odd] = d; break; case 0xd000: r[9 + odd] = d; break;
                case 0xe000: if (!odd) r[11] = d; else g.irqLat = d; break;
                case 0xf000: gVrcIrqW(odd ? 2 : 1, d); break;
            }
            gUpd();
        }
        break;
    case 32:
        if (hi) { switch (a & 0xf000) { case 0x8000: r[0] = d & 31; break; case 0x9000: r[2] = d >> 1 & 1; r[3] = d & 1; break; case 0xa000: r[1] = d & 31; break; case 0xb000: r[4 + (a & 7)] = d; break; } gUpd(); }
        break;
    case 33: case 48:
        if (hi) {
            switch (a & 0xe003) {
                case 0x8000: r[0] = d & 63; if (mapper == 33) r[8] = d & 0x40; break; case 0x8001: r[1] = d & 63; break;
                case 0x8002: r[2] = d; break; case 0x8003: r[3] = d; break;
                case 0xa000: case 0xa001: case 0xa002: case 0xa003: r[4 + (a & 3)] = d; break;
                case 0xc000: if (mapper == 48) mlat = d ^ 0xff; break; case 0xc001: if (mapper == 48) { mcnt = 0; mrel = 1; } break;
                case 0xc002: if (mapper == 48) men = 1; break; case 0xc003: if (mapper == 48) { men = 0; irq = 0; } break;
                case 0xe000: if (mapper == 48) r[8] = d & 0x40; break;
            }
            gUpd();
        }
        break;
    case 64: case 158:
        if (hi) {
            switch (a & 0xe001) {
                case 0x8000: r[16] = d; break;
                case 0x8001: { int i = r[16] & 15; if (i < 10 || i == 15) r[i] = d; break; }
                case 0xa000: r[17] = d; break;
                case 0xc000: mlat = d; break; case 0xc001: g.irqCtl = d & 1; mrel = 1; mcnt = 0; g.irqPre = 0; break;
                case 0xe000: men = 0; irq = 0; break; case 0xe001: men = 1; break;
            }
            gUpd();
        }
        break;
    case 65:
        if (hi) {
            switch (a & 0xf007) {
                case 0x8000: r[0] = d; break; case 0xa000: r[1] = d; break; case 0xc000: r[2] = d; break;
                case 0xb000: case 0xb001: case 0xb002: case 0xb003: case 0xb004: case 0xb005: case 0xb006: case 0xb007: r[3 + (a & 7)] = d; break;
                case 0x9001: r[11] = d; break;
                case 0x9003: g.irqEn = d >> 7; irq = 0; break;
                case 0x9004: g.irqCnt = g.irqLat; irq = 0; break;
                case 0x9005: g.irqLat = (g.irqLat & 255) | d << 8; break; case 0x9006: g.irqLat = (g.irqLat & 0xff00) | d; break;
            }
            gUpd();
        }
        break;
    case 67:
        if (hi) {
            switch (a & 0xf800) {
                case 0x8800: r[1] = d; break; case 0x9800: r[2] = d; break; case 0xa800: r[3] = d; break; case 0xb800: r[4] = d; break;
                case 0xc800: if (!g.irqAux) g.irqCnt = (g.irqCnt & 255) | d << 8; else g.irqCnt = (g.irqCnt & 0xff00) | d; g.irqAux ^= 1; break;
                case 0xd800: g.irqAux = 0; g.irqEn = d >> 4 & 1; irq = 0; break;
                case 0xe800: r[5] = d & 3; break; case 0xf800: r[0] = d; break;
            }
            gUpd();
        }
        break;
    case 68:
        if (hi) { switch (a & 0xf000) { case 0x8000: r[1] = d; break; case 0x9000: r[2] = d; break; case 0xa000: r[3] = d; break; case 0xb000: r[4] = d; break; case 0xc000: r[7] = d; break; case 0xd000: r[8] = d; break; case 0xe000: r[6] = d; break; case 0xf000: r[0] = d; break; } gUpd(); }
        break;
    case 69:
        if (hi) {
            switch (a & 0xe000) {
                case 0x8000: g.cmd = d & 15; break;
                case 0xa000: { int c = g.cmd; r[c] = d; if (c == 13) irq = 0; else if (c == 14) g.irqCnt = (g.irqCnt & 0xff00) | d; else if (c == 15) g.irqCnt = (g.irqCnt & 255) | d << 8; gUpd(); break; }
                case 0xc000: g.sa = d & 15; break;
                case 0xe000: g.ayr[g.sa & 15] = (u8)d; if ((g.sa & 15) == 13) s5Env(); break;
            }
        }
        break;
    case 73:
        if (hi) {
            switch (a & 0xf000) {
                case 0x8000: g.irqLat = (g.irqLat & 0xfff0) | (d & 15); break; case 0x9000: g.irqLat = (g.irqLat & 0xff0f) | (d & 15) << 4; break;
                case 0xa000: g.irqLat = (g.irqLat & 0xf0ff) | (d & 15) << 8; break; case 0xb000: g.irqLat = (g.irqLat & 0x0fff) | (d & 15) << 12; break;
                case 0xc000: g.irqCtl = d & 7; irq = 0; if (d & 2) g.irqCnt = g.irqLat; break;
                case 0xd000: irq = 0; g.irqCtl = (g.irqCtl & ~2) | (g.irqCtl & 1) << 1; break;
                case 0xf000: r[0] = d & 7; break;
            }
            gUpd();
        }
        break;
    case 75:
        if (hi) { switch (a & 0xf000) { case 0x8000: r[0] = d & 15; break; case 0x9000: r[3] = d & 7; break; case 0xa000: r[1] = d & 15; break; case 0xc000: r[2] = d & 15; break; case 0xe000: r[4] = d & 15; break; case 0xf000: r[5] = d & 15; break; } gUpd(); }
        break;
    case 76: case 88: case 95: case 154: case 206:
        if (hi && a < 0xa000) { if (!(a & 1)) { r[8] = d & 7; if (mapper == 154) r[9] = d; } else r[r[8] & 7] = d; gUpd(); }
        break;
    case 80: case 207:
        if (a >= 0x7ef0 && a <= 0x7eff) { int i = a - 0x7ef0; if (i >= 10) i &= ~1; if (i == 7) i = 6; r[i] = d; gUpd(); }
        break;
    case 82: if (a >= 0x7ef0 && a <= 0x7efc) { r[a - 0x7ef0] = d; gUpd(); } break;
    case 112:
        if (hi) { switch (a & 0xe001) { case 0x8000: g.cmd = d & 7; break; case 0xa000: r[g.cmd] = d; break; case 0xe000: r[8] = d; break; } gUpd(); }
        break;
    case 40: if (hi) { switch (a & 0xe000) { case 0x8000: g.irqEn = 0; g.irqCnt = 0; irq = 0; break; case 0xa000: g.irqEn = 1; break; case 0xe000: r[0] = d; break; } gUpd(); } break;
    case 42:
        if (hi) { switch (a & 0xe003) { case 0xe000: r[0] = d; break; case 0xe001: r[1] = d; break; case 0xe002: g.irqEn = d >> 1 & 1; if (!g.irqEn) { g.irqCnt = 0; irq = 0; } break; } gUpd(); }
        break;
    case 50:
        if (a >= 0x4020 && a < 0x6000) {
            if ((a & 0x4120) == 0x4020) { r[0] = d; gUpd(); } else if ((a & 0x4120) == 0x4120) { g.irqEn = d & 1; if (!g.irqEn) { g.irqCnt = 0; irq = 0; } }
        }
        break;
    default:
        if (gIsMmc3Clone()) gm3Wr(a, d); else gWr3(a, d);
        break;
    }
    if (a >= 0x6000 && a < 0x8000 && g.p6 < 0 && g.wen) { size_t i = (size_t)g.wb * 8192 + (a - 0x6000); if (i < sram.size()) sram[i] = (u8)d; }
}

// ---- per CPU cycle: IRQ counters and expansion audio ------------------------------------------------------------------
static void gCycle() {
    Gs& g = gs;
    switch (mapper) {
    case 21: case 22: case 23: case 25: case 24: case 26: case 85:
        if (g.irqCtl & 2) { if (g.irqCtl & 4) gVrcClk(); else { g.irqPre -= 3; if (g.irqPre <= 0) { g.irqPre += 341; gVrcClk(); } } }
        break;
    case 16: case 153: case 159: if (g.irqEn) { if (g.irqCnt == 0) irq = 1; g.irqCnt = (g.irqCnt - 1) & 0xffff; } break;
    case 18: if (g.irqEn) { int m = g.irqCtl ? g.irqCtl : 0xffff, c = ((g.irqCnt & m) - 1) & m; g.irqCnt = (g.irqCnt & ~m) | c; if (c == 0) irq = 1; } break;
    case 19: if (g.irqEn && g.irqCnt != 0x7fff) { if (++g.irqCnt == 0x7fff) irq = 1; } break;
    case 65: if (g.irqEn && g.irqCnt) { if (--g.irqCnt == 0) { irq = 1; g.irqEn = 0; } } break;
    case 67: if (g.irqEn) { g.irqCnt = (g.irqCnt - 1) & 0xffff; if (g.irqCnt == 0xffff) { irq = 1; g.irqEn = 0; } } break;
    case 69: if (g.r[13] & 0x80) { g.irqCnt = (g.irqCnt - 1) & 0xffff; if (g.irqCnt == 0xffff && (g.r[13] & 1)) irq = 1; } break;
    case 73: case 142:
        if (g.irqCtl & 2) {
            if (g.irqCtl & 4) { int lo = (g.irqCnt & 255) + 1; if (lo > 255) { g.irqCnt = (g.irqCnt & 0xff00) | (g.irqLat & 255); irq = 1; } else g.irqCnt = (g.irqCnt & 0xff00) | lo; }
            else { if (g.irqCnt == 0xffff) { g.irqCnt = g.irqLat; irq = 1; } else g.irqCnt++; }
        }
        break;
    case 40: case 43: case 50: if (g.irqEn && ++g.irqCnt == 4096) { irq = 1; g.irqEn = 0; } break;
    case 117: if (mlat == 0) irq = 0; else if (irq && men) men = 0; break;
    case 91:
        if (gSub == 1) { if (g.irqEn) { g.irqPre = (g.irqPre + 1) & 3; if (!g.irqPre) { g.irqCnt -= 5; if (g.irqCnt <= 0) { g.irqCnt = 0; irq = 1; g.irqEn = 0; } } } }
        else if (irq && men) men = 0;
        break;      // one-shot, and never with a zero latch
    case 6: case 17: if (g.irqEn) { g.irqCnt = (g.irqCnt + 1) & 0xffff; if (!g.irqCnt) { irq = 1; g.irqEn = 0; } } break;
    case 42: if (g.irqEn) { g.irqCnt = (g.irqCnt + 1) & 0x7fff; irq = (g.irqCnt & 0x6000) == 0x6000; } break;
    case 64: case 158: if (g.irqCtl & 1) { g.irqPre = (g.irqPre + 1) & 3; if (!g.irqPre) mmcClk(); } break;
    }
    if (mapper == 24 || mapper == 26 || mapper == 19 || mapper == 69 || mapper == 85) gAudTick();
}

// ---- power on, loading ---------------------------------------------------------------------------------------------
static void gReset() {
    memset(&gs, 0, sizeof gs); gs.wen = 1; gs.p6 = -1; gs.lat[0] = gs.lat[1] = 1; gAo = 0;
    switch (mapper) {
    case 16: case 159: gs.wen = 0; gs.ee[7] = mapper == 159 ? 1 : 2; gs.ee[4] = 1; break;
    case 23: if (gOrig == 183) gs.wen = 0; break;
    case 38: case 40: case 42: case 46: case 47: case 50: case 85: case 86: case 87: case 140: case 184: case 37: case 45: case 49: case 52: case 115: case 205: case 91: case 193: case 41: gs.wen = 0; break;
    case 31: gs.r[7] = -1; break;
    case 185: gs.r[1] = 1; break;
    case 19: { int b = gHdrMir == 0 ? 0 : 1; for (int i = 0; i < 4; i++) gs.r[11 + i] = 0xe0 | (gHdrMir == 0 ? (i & 1) : (i >> 1)); (void)b; break; }
    case 77: gmir(4); break;
    case 28: gs.r[2] = 0x3f; gs.r[3] = 0xff; break;
    case 246: gs.r[3] = -1; break;
    case 17: gs.r[3] = -1; break;
    case 230: gs.r[1] = 1; break;
    case 108: case 125: case 111: case 36: case 43: case 142: gs.wen = 0; break;
    }
    gmir(gHdrMir); if (mapper == 156) gmir(2); gUpd();
}
static void gClear() { vsOn = false; gm = false; gLine = false; gLatch = false; gCycOn = false; gCramBase = -1; gCramKB = 0; gAo = 0; }
static void gSetup(const u8* d, bool n2, int mp) {
    gInitSup(); gClear(); gm = true; mapper = mp;
    gSub = n2 ? d[8] >> 4 : 0; if (gOrig == 27) gSub = 1; else if (gOrig == 183 || gOrig == 252 || gOrig == 253) gSub = 2; gHdrFour = (d[6] & 8) != 0; gHdrMir = gHdrFour ? 4 : ((d[6] & 1) ? 0 : 1);
    gLatch = (mp == 9 || mp == 10);
    if (chrRam) {
        size_t sz = 8192; if (mp == 13) sz = 16384; else if (mp == 30 || mp == 96 || mp == 28 || mp == 29 || mp == 6 || mp == 8 || mp == 17 || mp == 111) sz = 32768;
        if (n2 && (d[11] & 15)) sz = std::max<size_t>(sz, (size_t)64 << (d[11] & 15));
        chr.assign(sz, 0);
    } else {
        int kb = mp == 77 ? 6 : mp == 119 ? 8 : mp == 74 ? 2 : mp == 192 ? 4 : mp == 194 ? 2 : mp == 195 ? 4 : mp == 191 ? 2 : (gOrig == 252 || gOrig == 253) ? 2 : 0;
        if (kb) { gCramBase = (int)chr.size(); gCramKB = kb; chr.resize(chr.size() + kb * 1024, 0); }
    }
    size_t ws = 8192;
    if (n2) { size_t a = (d[10] & 15) ? ((size_t)64 << (d[10] & 15)) : 0, b = (d[10] >> 4) ? ((size_t)64 << (d[10] >> 4)) : 0; if (a + b > ws) ws = std::min<size_t>(a + b, 1u << 20); }
    sram.assign(ws, 0); hasRam = 1;
    if (mp == 16) { sram.assign(256, 0); hasBattery = true; } else if (mp == 159) { sram.assign(128, 0); hasBattery = true; }
    gCycOn = false; static const int CY[] = {6, 17, 43, 91, 117, 142, 16, 18, 19, 21, 22, 23, 24, 25, 26, 40, 42, 50, 64, 65, 67, 69, 73, 85, 153, 158, 159};
    for (int m : CY) if (m == mp) gCycOn = true;
}

} // namespace nes
