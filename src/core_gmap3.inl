// Included by nes_core.cpp after core_gmap2.inl: the second batch of generic-engine mappers (slot rebuild gUpd3, writes gWr3, low reads gRd3).
namespace nes {

static void gUpd3() {
    Gs& g = gs; int* r = g.r;
    switch (mapper) {
    case 28: {                                           // Action 53: r0 CHR, r1 inner PRG, r2 mode, r3 outer PRG
        int pm = r[2] >> 2 & 3, mask = (2 << (r[2] >> 4 & 3)) - 1, base = (r[3] << 1) & ~mask, in = r[1];
        if (pm < 2) { int b = base | ((in << 1) & mask); gp16(0, b); gp16(2, b | 1); }
        else if (pm == 2) { gp16(0, base); gp16(2, base | (in & mask)); }
        else { gp16(0, base | (in & mask)); gp16(2, base | mask); }
        gc8(r[0] & 3); break; }
    case 29: gp16(0, r[0] >> 2 & 31); gp16(2, -1); gc8(r[0] & 3); break;
    case 39: gp32(r[0]); break;
    case 41: gp32(r[0] & 7); gc8(r[1]); gmir(r[0] & 0x20 ? 1 : 0); break;
    case 59: { int a = r[0]; gc8(a & 7); if (a & 0x80) { gp16(0, a >> 4 & 7); gp16(2, a >> 4 & 7); } else gp32(a >> 5 & 3); gmir(a & 8 ? 1 : 0); break; }
    case 81: gp16(0, r[0] >> 2 & 3); gp16(2, -1); gc8(r[0] & 3); break;
    case 91: {                                           // submapper 0: JY830623C / YY840238C (outer bank $8000-$9FFF), submapper 1: EJ-006-1 (Super Fighter III)
        int pp = gSub == 1 ? 0 : r[6] >> 1 & 3, c = gSub == 1 ? 0 : r[6] & 1;
        if (gSub == 1) { gp8(0, r[4]); gp8(1, r[5]); gp8(2, -2); gp8(3, -1); }
        else { gp8(0, (r[4] & 15) | pp << 4); gp8(1, (r[5] & 15) | pp << 4); gp8(2, 14 | pp << 4); gp8(3, 15 | pp << 4); }
        for (int i = 0; i < 4; i++) gc2(i * 2, r[i] | c << 8);
        break; }
    case 117: for (int i = 0; i < 3; i++) gp8(i, r[i]); gp8(3, -1); for (int i = 0; i < 8; i++) gc1(i, r[4 + i]); break;
    case 149: gc8(r[0] >> 7); break;
    case 156:
        gp16(0, r[16]); gp16(2, -1); for (int i = 0; i < 8; i++) gc1(i, r[i] | r[8 + i] << 8);
        if (r[18]) gmir(r[17] & 1 ? 1 : 0);
        break;
    case 171: gc4(0, r[0]); gc4(4, r[1]); break;
    case 193: gc4(0, r[0] >> 2); gc2(4, r[1] >> 1); gc2(6, r[2] >> 1); gp8(0, r[3]); gp8(1, -3); gp8(2, -2); gp8(3, -1); break;
    case 216: gp32(r[0] & 1); gc8(r[0] >> 1 & 7); break;
    case 227: {                                          // address latch [m L Q O Q Q P P p M S] (A10..A0), see NESdev "INES Mapper 227"
        int a = r[0], S = a & 1, O = a >> 7 & 1, L = a >> 9 & 1, I = a >> 2 & 7;
        int base = ((a >> 8 & 1) << 2 | (a >> 5 & 3)) << 3;
        gp16(0, base | (S ? I & 6 : I));
        gp16(2, base | (O ? (S ? (I & 6) | 1 : I) : (L ? 7 : 0)));
        gmir(a & 2 ? 1 : 0); break; }
    case 228: {                                          // Action 52: A13 mirroring, A12-A11 PRG chip (chip 2 is open bus), A10-A6 page, A5 mode
        int a = r[0], hh = a >> 11 & 3, pg = a >> 6 & 31;
        if (hh == 2) for (int i = 0; i < 8; i++) g.p[i] = -1;
        else { int bank = (hh == 3 ? 2 : hh) << 5 | pg; if (a & 0x20) { gp16(0, bank); gp16(2, bank); } else { gp16(0, bank & ~1); gp16(2, bank | 1); } }
        gc8((a & 15) << 2 | (r[1] & 3)); gmir(a & 0x2000 ? 1 : 0); break; }
    case 231: gp16(0, r[0] & 0x1e); gp16(2, (r[0] & 0x1e) | (r[0] >> 5 & 1)); gmir(r[0] & 0x80 ? 1 : 0); break;
    case 6: gp16(0, r[0] >> 2 & 15); gp16(2, 7); gc8(r[0] & 3); break;
    case 8: gp16(0, r[0] >> 3); gp16(2, 1); gc8(r[0] & 7); break;
    case 17: for (int i = 0; i < 4; i++) gp8(i, r[i]); for (int i = 0; i < 8; i++) gc1(i, r[4 + i]); break;
    case 15: {                                           // K-1029: A0-A1 = banking mode, D0-D5 = PRG A19..A14, D6 = mirroring, D7 = PRG A13 (mode 2 only)
        int b = r[1] & 0x3f, pp = r[1] >> 7;
        switch (r[0] & 3) {
        case 0: gp16(0, b & 0x3e); gp16(2, (b & 0x3e) | 1); break;
        case 1: gp16(0, b); gp16(2, b | 7); break;
        case 2: for (int i = 0; i < 4; i++) gp8(i, (b << 1) | pp); break;
        default: gp16(0, b); gp16(2, b); break;
        }
        gmir(r[1] & 0x40 ? 1 : 0); break; }
    case 57: {                                           // GK 47-in-1: $8000 [C H . . . . A A], $8800 [P P P O M B b b]
        int A = r[0], B = r[1], lo = A & 0x80 ? B & 3 : A & 3, P = B >> 5 & 7;
        gc8((A >> 6 & 1) << 3 | (B >> 2 & 1) << 2 | lo);
        if (B & 0x10) gp32(P >> 1); else { gp16(0, P); gp16(2, P); }
        gmir(B & 8 ? 1 : 0); break; }
    case 99: {                                           // Vs. System: $4016 bit 2 picks the 8 KB CHR bank (and, on the 40 KB Gumshoe board, the extra 8 KB PRG at $8000)
        size_t n = prg.size();
        if (n == 24576) { g.p[0] = g.p[1] = -1; gp8(1, 0); gp8(2, 1); gp8(3, 2); }          // 24 KB images sit at $A000-$FFFF
        else if (n == 40960) { gp32(0); if (r[0] & 1) { g.p[0] = 32768; g.p[1] = 32768 + 4096; } }
        if (chr.size() >= 16384) gc8(r[0] & 1);
        break; }
    case 62: {                                           // Super 700-in-1: A~[. . p p p p p p M P O C C C C C], D~[. . . . . . c c]
        int a = r[0], prg = (a >> 6 & 1) << 6 | (a >> 8 & 63);
        if (a & 0x20) { gp16(0, prg); gp16(2, prg); } else gp32(prg >> 1);
        gc8((a & 31) << 2 | (r[1] & 3)); gmir(a & 0x80 ? 1 : 0); break; }
    case 190: gp16(0, r[0] & 7); gp16(2, 0); for (int i = 0; i < 4; i++) gc2(i * 2, r[1 + i]); break;
    case 60: gp16(0, r[0]); gp16(2, r[0]); gc8(r[0]); break;
    case 108: g.p6 = P4((r[0] & 255) * 2); gp8(0, -4); gp8(1, -3); gp8(2, -2); gp8(3, -1); break;
    case 125: g.p6 = P4((r[0] & 255) * 2); gp8(0, -4); gp8(1, -3); gp8(2, -2); gp8(3, -1); break;
    case 111: {
        gp32(r[0] & 15); gc8(r[0] >> 4 & 1);
        for (int i = 0; i < 4; i++) g.n[i] = 16384 + ((r[0] >> 5 & 1) << 13) + i * 1024;   // 8 KB page: 4 KB nametables + 4 KB bonus RAM at $3000
        break; }
    case 179: gp32(r[0] >> 1); break;
    case 188: { int v = r[0], p = v & 0x10 ? v & 7 : (v & 7) + 8; gp16(0, p); gp16(2, 7); break; }
    case 214: gp16(0, r[0] >> 2 & 3); gp16(2, r[0] >> 2 & 3); gc8(r[0] & 3); break;
    case 230:
        if (r[1]) { gp16(0, r[0] & 7); gp16(2, 7); gmir(0); }
        else { int bk = (r[0] & 31) + 8; if (r[0] & 0x20) { gp16(0, bk); gp16(2, bk); } else gp32(bk >> 1); gmir(r[0] & 0x40 ? 0 : 1); }
        break;
    case 233: {
        int p = (r[0] & 31) | r[1] << 5; if (r[0] & 0x20) { gp16(0, p); gp16(2, p); } else gp32(p >> 1);
        switch (r[0] >> 6 & 3) { case 0: g.n[0] = g.n[1] = g.n[2] = -1; g.n[3] = -2; break; case 1: gmir(0); break; case 2: gmir(1); break; default: gmir(3); }
        break; }
    case 234: {                                          // Maxi 15: outer M O Q q B B B b (latched from the bus), inner . c C C . . . P
        int Q = r[0] >> 5 & 1, q = r[0] >> 4 & 1, p32, c8;
        if (r[0] & 0x40) { p32 = (r[0] & 14) | (r[1] & 1); c8 = (r[0] & 14) << 2 | (r[1] >> 4 & 7); }
        else { p32 = r[0] & 15; c8 = (r[0] & 15) << 2 | (r[1] >> 4 & 3); }
        if (Q && q) { for (int i = 0; i < 8; i++) { g.p[i] = -1; g.c[i] = -1; } }          // ROMs 3+4 disabled: open bus
        else { gp32(p32 | Q << 4); gc8(c8 | Q << 6); }
        gmir(r[0] & 0x80 ? 1 : 0); break; }
    case 244: gp32(r[0]); gc8(r[1]); break;
    case 36: gp32(r[5] & 3); gc8(r[4] & 15); break;
    case 142: g.p6 = P4((r[4] & 15) * 2); gp8(0, r[1]); gp8(1, r[2]); gp8(2, r[3]); gp8(3, -1); break;
    case 43: { static const int T[8] = {4, 3, 4, 4, 4, 7, 5, 6}; g.p6 = P4(4); gp8(0, 1); gp8(1, 0); gp8(2, T[r[0] & 7]); gp8(3, 9); break; }
    case 246: for (int i = 0; i < 4; i++) gp8(i, r[i]); for (int i = 0; i < 4; i++) gc2(i * 2, r[4 + i]); break;
    }
}
static void g234(int a, int v) {      // Maxi-15: the outer registers latch the ROM byte seen on the bus
    Gs& g = gs; bool ch = false;
    if (a >= 0xff80 && a <= 0xff9f) { if (!(g.r[0] & 0x3f)) { g.r[0] = v; ch = true; } }
    else if (a >= 0xffe8 && a <= 0xfff7) { g.r[1] = v; ch = true; }
    if (ch) gUpd();
}
static void gWr3(int a, int d) {
    Gs& g = gs; int* r = g.r; bool hi = a >= 0x8000;
    switch (mapper) {
    case 28:
        if (a >= 0x5000 && a < 0x6000) { r[4] = d & 0x81; break; }
        if (hi) {
            int rg = r[4];
            if (rg == 0) r[0] = d; else if (rg == 1) r[1] = d; else if (rg == 0x80) r[2] = d; else r[3] = d;
            if (!(r[2] & 2)) { if (rg == 0x80) gmir(2 + (d & 1)); else gmir(2 + (d >> 4 & 1)); }
            else if (rg == 0x80) gmir(d & 1 ? 1 : 0);
            gUpd();
        }
        break;
    case 29: case 39: case 149: if (hi) { r[0] = d; gUpd(); } break;
    case 41:
        if (a >= 0x6000 && a < 0x6800) { r[0] = a; r[1] = (r[1] & 3) | (a >> 1 & 0xc); r[3] = a >> 2 & 1; gUpd(); }
        else if (hi && r[3]) { r[1] = (r[1] & 0xc) | ((d & gPeek(a)) & 3); gUpd(); }   // bus conflict
        break;
    case 59: case 81: case 216: case 227: case 231: if (hi) { r[0] = a; gUpd(); } break;
    case 228: if (hi) { r[0] = a; r[1] = d; gUpd(); } break;
    case 91:
        if (a >= 0x6000 && a < 0x8000) {
            int m = gSub == 1 ? (a & 0xf007) : (a & 0xf003);
            if (m >= 0x6000 && m <= 0x6003) r[m & 3] = d;
            else if (m == 0x7000 || m == 0x7001) r[4 + (m & 1)] = d;
            else if (gSub == 1) {
                if (m == 0x6004) gmir(1); else if (m == 0x6005) gmir(0);
                else if (m == 0x6006) g.irqCnt = (g.irqCnt & 0xff00) | d; else if (m == 0x6007) g.irqCnt = (g.irqCnt & 255) | d << 8;
                else if (m == 0x7006) { g.irqEn = 0; irq = 0; } else if (m == 0x7007) { g.irqEn = 1; g.irqPre = 0; }
            } else {
                if (m == 0x7002) { men = 0; irq = 0; } else if (m == 0x7003) { mlat = 8; mcnt = 8; mrel = 0; men = 1; irq = 0; }   // 64 A12 rises = 8 scanlines
            }
            gUpd();
        } else if (hi && a < 0xa000 && gSub != 1) { r[6] = d; gUpd(); }
        break;
    case 117:                                            // Future Media: PRG $8000-$8002, CHR $A000-$A007, IRQ $C000-$C002 / $E000 (NESdev "INES Mapper 117")
        if (hi) {
            switch (a & 0xe000) {
                case 0x8000: if ((a & 3) < 3) r[a & 3] = d; break;
                case 0xa000: if (!(a & 8)) r[4 + (a & 7)] = d; break;
                case 0xc000: if ((a & 3) < 3) { mlat = d; mcnt = d; mrel = 0; irq = 0; } break;
                case 0xe000: men = d & 1; break;
            }
            gUpd();
        }
        break;
    case 156:
        if (a >= 0xc000 && a <= 0xc014) {
            if (a < 0xc004) r[a & 3] = d; else if (a < 0xc008) r[4 + (a & 3)] = d;
            else if (a < 0xc00c) r[8 + (a & 3)] = d; else if (a < 0xc010) r[12 + (a & 3)] = d;
            else if (a == 0xc010) r[16] = d; else if (a == 0xc014) { r[17] = d; r[18] = 1; }
            gUpd();
        }
        break;
    case 171: if (hi) { if ((a & 0xf080) == 0xf000) r[0] = d; else if ((a & 0xf080) == 0xf080) r[1] = d; gUpd(); } break;
    case 193: if (a >= 0x6000 && a < 0x8000) { r[a & 3] = d; gUpd(); } break;
    case 246: if (a >= 0x6000 && a < 0x6800) { r[a & 7] = d; gUpd(); } break;
    case 6: case 8: case 17:
        if (mapper != 8) {
            if (a == 0x42fe) { gmir(2 + (d >> 4 & 1)); break; } if (a == 0x42ff) { gmir(d & 0x10 ? 1 : 0); break; }
            if (a == 0x4501) { g.irqEn = 0; irq = 0; break; } if (a == 0x4502) { g.irqCnt = (g.irqCnt & 0xff00) | d; break; }
            if (a == 0x4503) { g.irqCnt = (g.irqCnt & 255) | d << 8; g.irqEn = 1; irq = 0; break; }
        }
        if (mapper == 17) { if (a >= 0x4504 && a <= 0x4507) { r[a - 0x4504] = d; gUpd(); } else if (a >= 0x4510 && a <= 0x4517) { r[4 + a - 0x4510] = d; gUpd(); } }
        else if (hi) { r[0] = d; gUpd(); }
        break;
    case 15: if (hi) { r[0] = a; r[1] = d; gUpd(); } break;
    case 190: if (hi) { if ((a & 0xe000) == 0xa000) r[1 + (a & 3)] = d; else if (!(a & 0x2000)) r[0] = d; gUpd(); } break;
    case 62: if (hi) { r[0] = a; r[1] = d; gUpd(); } break;
    case 57: if (hi) { if (a & 0x800) r[1] = d; else r[0] = d; gUpd(); } break;
    case 36:                                                  // TXC 01-22000-400: r0 RR, r1 invert, r2 PP, r3 increment, r4 CHR, r5 PRG
        if (hi) { r[5] = r[0] & 3; gUpd(); break; }
        if (a >= 0x4000 && a < 0x6000) {
            if ((a & 0xe200) == 0x4200) { r[4] = d & 15; gUpd(); }
            switch (a & 0xe103) {
                case 0x4100: if (r[3]) r[0] = (r[0] + 1) & 3; else r[0] = r[1] ? ~r[2] & 3 : r[2]; break;
                case 0x4101: r[1] = d >> 4 & 1; break;
                case 0x4102: r[2] = d >> 4 & 3; break;
                case 0x4103: r[3] = d >> 4 & 1; break;
            }
        }
        break;
    case 142:
        if (hi) {
            switch (a & 0xf000) {
                case 0x8000: g.irqLat = (g.irqLat & 0xfff0) | (d & 15); break; case 0x9000: g.irqLat = (g.irqLat & 0xff0f) | (d & 15) << 4; break;
                case 0xa000: g.irqLat = (g.irqLat & 0xf0ff) | (d & 15) << 8; break; case 0xb000: g.irqLat = (g.irqLat & 0x0fff) | (d & 15) << 12; break;
                case 0xc000: g.irqCtl = d & 7; irq = 0; if (d & 2) g.irqCnt = g.irqLat; break;
                case 0xd000: irq = 0; break;
                case 0xe000: r[0] = d & 7; break;
                case 0xf000: if (r[0] >= 1 && r[0] <= 4) r[r[0]] = d & 15; break;
            }
            gUpd();
        }
        break;
    case 43:
        if ((a & 0x71ff) == 0x4022) { r[0] = d & 7; gUpd(); }
        else if ((a & 0x71ff) == 0x4122 || (a & 0xf1ff) == 0x8122) { g.irqEn = d & 1; if (!g.irqEn) { g.irqCnt = 0; irq = 0; } }
        break;
    case 108: if (hi) { r[0] = d; gUpd(); } break;
    case 125: if (a >= 0x6000 && a < 0x8000) { r[0] = d; gUpd(); } break;
    case 111: if ((a >= 0x5000 && a < 0x6000) || (a >= 0x7000 && a < 0x8000)) { r[0] = d; gUpd(); } break;
    case 179: if (a >= 0x5000 && a < 0x6000) { r[0] = d; gUpd(); } else if (hi) gmir(d & 1 ? 1 : 0); break;
    case 188: case 230: case 233: if (hi) { r[0] = d; gUpd(); } break;
    case 214: if (hi) { r[0] = a; gUpd(); } break;
    case 234: if (hi && ((a >= 0xff80 && a <= 0xff9f) || (a >= 0xffe8 && a <= 0xfff7))) g234(a, d & gPeek(a)); break;   // bus conflict
    case 244:
        if (a >= 0x8065 && a <= 0x80e4) {
            static const u8 PP[4][4] = {{0, 1, 2, 3}, {3, 2, 1, 0}, {0, 2, 1, 3}, {3, 1, 2, 0}};
            static const u8 CP[8][8] = {{0, 1, 2, 3, 4, 5, 6, 7}, {0, 2, 1, 3, 4, 6, 5, 7}, {0, 1, 4, 5, 2, 3, 6, 7}, {0, 4, 1, 5, 2, 6, 3, 7}, {0, 4, 2, 6, 1, 5, 3, 7}, {0, 2, 4, 6, 1, 3, 5, 7}, {7, 6, 5, 4, 3, 2, 1, 0}, {7, 6, 5, 4, 3, 2, 1, 0}};
            if (d & 8) r[1] = CP[d >> 4 & 7][d & 7]; else r[0] = PP[d >> 4 & 3][d & 3];
            gUpd();
        }
        break;
    }
}
static void gSoftReset() {          // the console reset button reaches the cartridge: reset-driven multicarts change game here
    Gs& g = gs;
    switch (mapper) {
    case 60: g.r[0] = (g.r[0] + 1) & 3; gUpd(); break;
    case 41: g.r[0] = g.r[1] = g.r[3] = 0; gUpd(); break;
    case 230: g.r[1] ^= 1; g.r[0] = 0; gUpd(); break;
    case 233: g.r[1] ^= 1; g.r[0] = 0; gUpd(); break;
    case 234: g.r[0] = g.r[1] = 0; gUpd(); break;
    }
}
static int gRd3(int a) {
    if (mapper == 36 && (a & 0xe100) == 0x4100) return (bus & 0xcf) | (gs.r[0] & 3) << 4;
    if (mapper == 43 && a >= 0x5000 && a < 0x6000) return PRG(8 * 8192 + (a & 0x7ff));
    if (mapper == 143 && a >= 0x4100 && a < 0x6000 && (a & 0x100)) return (~a & 0x3f) | (bus & 0xc0);
    return -1;
}

} // namespace nes
