// Included by nes_core.cpp (after core_mappers.inl). The "generic mapper engine": every iNES mapper that is not one of the hand-ported
// ones (0-5, 63, 90, FDS, Study Box). It works with slot tables that the register writes recompute:
//     PRG  8 slots of 4 KB ($8000-$FFFF)      gs.p[]     byte offset into prg, -1 = open bus
//     CHR  8 slots of 1 KB ($0000-$1FFF)      gs.c[]     byte offset into chr, -1 = disabled, -2/-3 = CIRAM page 0/1
//     NT   4 slots of 1 KB ($2000-$2FFF)      gs.n[]     -(k+1) = RAM page k (0,1 CIRAM; 2,3 extra RAM), >= 0 = byte offset into chr
//     $6000-$7FFF                             gs.p6      PRG-ROM byte offset, or -1 for WRAM / open bus
// The register file is gs.r[]; gUpd() rebuilds the slot tables from it for the current mapper, gWr() decodes CPU writes,
// gRd() the few mapper-visible reads. Expansion audio (VRC6, VRC7, Namco 163, Sunsoft 5B) and the Bandai EEPROM live here too.
namespace nes {

struct GV6 { int vol[2], duty[2], cst[2], per[2], en[2], tm[2], st[2]; int sRate, sPer, sEn, sTm, sSt, sAcc, halt, shift; };
struct GN1 { int cnt, cur; int out[8]; };
struct GS5 { int div, tm[3], st[3], ntm, lfsr, etm, eStep, eDir, eHold, eOn, eLvl, ctr; };
struct GOp { double ph, lvl, fb0, fb1; int stg; };           // OPLL operator: phase, envelope level (0 loud .. 1 silent), stage 0 off 1 attack 2 decay 3 sustain 4 release
struct GV7 { u8 reg[0x40]; int sel; GOp op[6][2]; int cnt, fn[6], blk[6], key[6], sus[6], ins[6], vol[6]; double lfoA, lfoP, acc; double last; };
struct Gs {
    int r[40];
    int p[8], p6, c[8], n[4];
    int wen, wb;
    int irqEn, irqCnt, irqLat, irqCtl, irqPre, irqAux;
    int lat[2];
    int cmd, sa, sai;
    int ee[12];
    u8 iram[128], ayr[16];
    u8 xv[2048];
    GV6 v6; GN1 n1; GS5 s5; GV7 v7;
};
static int gHdrMir = 0, gSub = 0, gCramBase = -1, gCramKB = 0;
static Gs gs; static bool gm = false, gLine = false, gLatch = false, gCycOn = false, gNoLatch = false, gHdrFour = false;
static double gSmT = 0, gAo = 0;
static int gOrig = 0;                    // mapper number written in the file; differs from `mapper` for aliases (27, 183, 252, 253 run on the VRC2/4 code)
static bool gSup[256];

// ---- slot helpers -------------------------------------------------------------------------------------
static inline int gn4() { int n = (int)(prg.size() >> 12); return n < 1 ? 1 : n; }
static inline int gnp() { int n = (int)(prg.size() >> 13); return n < 1 ? 1 : n; }
static inline int gnc() { int n = (int)((gCramBase >= 0 ? (size_t)gCramBase : chr.size()) >> 10); return n < 1 ? 1 : n; }   // ROM banks only: a RAM tail is not reachable by plain bank numbers
static inline int P4(int b) { int n = gn4(); b %= n; if (b < 0) b += n; return b << 12; }
static inline int C1(int b) { int n = gnc(); b %= n; if (b < 0) b += n; return b << 10; }
static void gp4(int s, int b) { gs.p[s & 7] = P4(b); }            // 4 KB slot s (0..7) <- 4 KB bank b
static void gp8(int s, int b) { gp4(s * 2, b * 2); gp4(s * 2 + 1, b * 2 + 1); }   // 8 KB slot s (0..3) <- 8 KB bank b (negative counts from the end)
static void gp16(int s, int b) { gp8(s, b * 2); gp8(s + 1, b * 2 + 1); }          // 16 KB at slot 0 or 2
static void gp32(int b) { gp16(0, b * 2); gp16(2, b * 2 + 1); }
static void gc1(int s, int b) { gs.c[s & 7] = C1(b); }
static void gc2(int s, int b) { gc1(s, b * 2); gc1(s + 1, b * 2 + 1); }
static void gc4(int s, int b) { gc2(s, b * 2); gc2(s + 2, b * 2 + 1); }
static void gc8(int b) { gc4(0, b * 2); gc4(4, b * 2 + 1); }
// mirroring: 0 vertical, 1 horizontal, 2 one-screen A, 3 one-screen B, 4 four-screen
static void gmir(int m) {
    static const int T[5][4] = {{-1, -2, -1, -2}, {-1, -1, -2, -2}, {-1, -1, -1, -1}, {-2, -2, -2, -2}, {-1, -2, -3, -4}};
    for (int i = 0; i < 4; i++) gs.n[i] = T[m < 0 || m > 4 ? 0 : m][i];
}
static inline u8* gRam(int k) { return k < 2 ? vram + (k << 10) : gs.xv + ((k - 2) << 10); }

// ---- PPU side access ----------------------------------------------------------------------------------
static void gLatchChk(int a) {      // MMC2 / MMC4 CHR latches: switch after the tile fetch
    int x = a & 0x3ff;
    if (mapper == 9) {
        if (a == 0x0fd8) gs.lat[0] = 0; else if (a == 0x0fe8) gs.lat[0] = 1;
        else if (a >= 0x1fd8 && a <= 0x1fdf) gs.lat[1] = 0; else if (a >= 0x1fe8 && a <= 0x1fef) gs.lat[1] = 1; else return;
    } else {
        if (a >= 0x0fd8 && a <= 0x0fdf) gs.lat[0] = 0; else if (a >= 0x0fe8 && a <= 0x0fef) gs.lat[0] = 1;
        else if (a >= 0x1fd8 && a <= 0x1fdf) gs.lat[1] = 0; else if (a >= 0x1fe8 && a <= 0x1fef) gs.lat[1] = 1; else return;
    }
    (void)x;
    gc4(0, gs.lat[0] ? gs.r[2] : gs.r[1]); gc4(4, gs.lat[1] ? gs.r[4] : gs.r[3]);
}
static int gchrRd(int a) {
    int c = gs.c[a >> 10 & 7], v;
    if (c >= 0) v = CHR(c + (a & 0x3ff)); else if (c == -1) v = 0; else v = vram[((-c - 2) << 10) | (a & 0x3ff)];
    if (gLatch && !gNoLatch) gLatchChk(a);
    return v;
}
static void gchrWr(int a, int d) {
    int c = gs.c[a >> 10 & 7];
    if (c >= 0) { size_t i = (size_t)c + (a & 0x3ff); if (i < chr.size() && (chrRam || (gCramBase >= 0 && (int)i >= gCramBase))) chr[i] = (u8)d; }
    else if (c <= -2) vram[((-c - 2) << 10) | (a & 0x3ff)] = (u8)d;
}
static int gNtRd(int a) {
    if (mapper == 96 && !gNoLatch && (a & 0x3ff) < 0x3c0) { gs.r[1] = a >> 8 & 3; gc4(0, (gs.r[0] & 4) | gs.r[1]); }
    int o = gs.n[a >> 10 & 3];
    return o < 0 ? gRam(-o - 1)[a & 0x3ff] : CHR(o + (a & 0x3ff) + (mapper == 111 && (a & 0x1000) ? 4096 : 0));   // GTROM: $3000-$3EFF is its own RAM
}
static void gNtWr(int a, int d) {
    int o = gs.n[a >> 10 & 3];
    if (o < 0) gRam(-o - 1)[a & 0x3ff] = (u8)d;
    else { if (mapper == 111 && (a & 0x1000)) o += 4096; if ((size_t)(o + (a & 0x3ff)) < chr.size() && (chrRam || (gCramBase >= 0 && o + (a & 0x3ff) >= gCramBase))) chr[o + (a & 0x3ff)] = (u8)d; }
}

// ---- Bandai serial EEPROM (24C01 mapper 159, 24C02 mapper 16) ------------------------------------------
// ee[]: 0 state (0 idle, 1 first byte, 2 word address, 3 write data, 4 read data), 1 bit count, 2 shift in, 3 address, 4 output (SDA from the chip),
//       5 sda, 6 scl, 7 type (1 = 24C01, 2 = 24C02), 8 byte being read out, 9 acknowledge clock pending, 10 release the line at the next falling edge
static void eeUpd(int sda, int scl) {
    int* e = gs.ee; size_t sz = e[7] == 1 ? 128 : 256;
    if (sram.size() < sz) { e[5] = sda; e[6] = scl; return; }
    if (e[6] && scl) {
        if (e[5] && !sda) { e[0] = 1; e[1] = 0; e[2] = 0; e[4] = 1; e[9] = 0; e[10] = 0; }          // start
        else if (!e[5] && sda) { e[0] = 0; e[4] = 1; e[9] = 0; e[10] = 0; }                           // stop
    } else if (!e[6] && scl) {                                                                        // SCL rising
        if (e[9]) { e[9] = 0; e[10] = 1; e[1] = 0; e[2] = 0; }
        else if (e[0] == 4) {
            if (e[1] < 8) e[1]++;
            else { e[1] = 0; if (!sda) { e[3] = (e[3] + 1) & (int)(sz - 1); e[8] = sram[e[3]]; } else e[0] = 0; }
        } else if (e[0] >= 1 && e[1] < 8) {
            e[2] = (e[2] << 1 | sda) & 255; e[1]++;
            if (e[1] == 8) {
                int v = e[2]; e[4] = 0; e[9] = 1;                                                     // acknowledge
                if (e[0] == 1) {
                    if (e[7] == 1) { e[3] = v >> 1 & 127; if (v & 1) { e[0] = 4; e[8] = sram[e[3]]; } else e[0] = 3; }
                    else if ((v & 0xf0) == 0xa0) { if (v & 1) { e[0] = 4; e[8] = sram[e[3] & 255]; } else e[0] = 2; }
                    else { e[0] = 0; e[4] = 1; e[9] = 0; }
                } else if (e[0] == 2) { e[3] = v; e[0] = 3; }
                else if (e[0] == 3) { sram[e[3] & (sz - 1)] = (u8)v; e[3] = e[7] == 1 ? (e[3] + 1) & 127 : ((e[3] & ~7) | ((e[3] + 1) & 7)); }
            }
        }
    } else if (e[6] && !scl) {                                                                        // SCL falling
        if (e[10]) { e[10] = 0; if (e[0] != 4) e[4] = 1; }
        if (e[0] == 4 && !e[9]) e[4] = e[1] < 8 ? (e[8] >> (7 - e[1]) & 1) : 1;
    }
    e[5] = sda; e[6] = scl;
}

} // namespace nes
