// Included by nes_core.cpp. Port of the FlipNES v1.95 JavaScript core: globals and forward declarations.
// Variable names follow the original so the two can be read side by side.
#include "data_gen.inc"

namespace nes {

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int64_t i64;

Hooks hooks;
static void msg(const std::string& s) { if (hooks.msg) hooks.msg(s.c_str()); }

u32 PAL[64];
u32 fb[61440]; u16 pxi[61440];
u8 ram[2048], vram[2048], pram[32], oam[256];
std::vector<u8> prg, chr, sram;
int byL8 = 0, bySpr = 0;
bool hasBattery = false;

static int gPrgProbe = -1;                         // index of the last PRG read: lets cpuPrgOffset() ask any mapper where a CPU address comes from
static inline int PRG(int i) { gPrgProbe = i; return (unsigned)i < prg.size() ? prg[i] : 0; }
static inline int CHR(int i) { return (unsigned)i < chr.size() ? chr[i] : 0; }

static u32 emph(u32 c, int e) {
    double r = c & 255, g = (c >> 8) & 255, b = (c >> 16) & 255;
    if (e & 1) { g *= .75; b *= .75; }
    if (e & 2) { r *= .75; b *= .75; }
    if (e & 4) { r *= .75; g *= .75; }
    return 0xFF000000u | (u32)(int)b << 16 | (u32)(int)g << 8 | (u32)(int)r;
}
// ---- Vs. System state (logic in core_vs.inl) ----
static bool vsOn = false;                         // a Vs. UniSystem ROM is loaded
static int vsPpuT = 0, vsPpuAuto = 0, vsHw = 0;   // current / detected PPU type (NES 2.0 numbering), hardware type
static bool vsRegSwap = false;                    // $2000/$2001 swapped (RC2C05 board wiring); separate from the palette because some dumps were patched back to the normal order
static bool vsSwap = false;                       // player 1 plays on $4017 (left stick) instead of $4016
static bool vsSwapSS = true;                      // the Vs. sticks read button "1"/"2" where a NES pad has Select, so Start and Select trade places
static int vsDipV = 0, vsCoinT[2] = {0, 0};       // DIP switches (bit 0 = switch 1), frames left on each "coin inserted" line
static bool vsSvc = false;                        // service button held
static u32 vsPalA[64];                            // palette of the RGB PPU
static u8 vsNt[4096];                             // the Vs. board always has 4 KB of nametable RAM (4-screen)
static inline u32 vsPcol(int v);
static inline u32 pcol(int v) { if (vsOn) return vsPcol(v); return (v >> 6) ? emph(PAL[v & 63], v >> 6) : PAL[v & 63]; }

std::vector<u8> romBytes; int romPrgOff = 0, romChrOff = 0;
std::string romName = "game.nes", romId;
int mapper = 0, vert = 0, prgB = 0, chrB = 0; bool chrRam = false;
int A, X, Y, sp, pc, p, nmi, cr, dmy = 0, stall = 0, bus = 0, ibus = 0, x5 = 0, pb = 0, hasRam = 1;
u8 pa[8];
static void pset(int v, int m) { pb = (pb & ~m) | (v & m); for (int i = 0; i < 8; i++) if (m >> i & 1) pa[i] = 0; }
int ctrl, mask, vbl, s0, ovf, v, t, fx, w, oa, buf, keys = 0, keys2 = 0, latch = 0, latch2 = 0, strobe = 0, hit = -1;
double debt = 0;
bool running = false, paused = false, ffw = false;
double mmcAt = -1;
int R[8] = {0, 2, 4, 5, 6, 7, 0, 1}, bsel = 0, mlat = 0, mcnt = 0, mrel = 0, men = 0, irq = 0;
static u8 bg_[256], sv_[256], sb_[256];

// cheats
static int sbRegA();   // Study Box RAM bank register (defined in core_studybox.inl)
int chtN = 0; struct ChtRam { int a, v, c; }; static std::vector<ChtRam> chtRam;
static int16_t chtV[32768], chtC[32768];
static void chtPoke() {
    for (auto& c : chtRam) {
        int a = c.a; u8* ar = a < 0x2000 ? ram : sram.data(); int i = a < 0x2000 ? (a & 0x7ff) : a - 0x6000; if (mapper == 186 && a >= 0x6000 && a < 0x8000) i += (sbRegA() >> 6 & 3) * 8192;
        if (a >= 0x2000 && (size_t)i >= sram.size()) continue;
        if (c.c >= 0 && ar[i] != c.c) continue;
        ar[i] = (u8)c.v;
    }
}
int cpro = 0, sub63 = 0, m63l = 0, m63n = 0, m63ob = 0; int32_t m63p[4];

// CPU bus cycles
bool inS = false; int tkd = 0, dmaCy = 0, dmaN = 0, dmcReq = 0, dmcDly = 0, tHi_dummy = 0, inOam = 0, dmaOn = 0;
i64 cyc = 0, tHi = 0;
int impK = 3;

// APU
struct Chan {
    int en = 0, len = 0, halt = 0, cst = 0, vol = 0, env = 0, ediv = 0, estart = 0, tm = 0, tp = 0, trig = 0;
    int duty = 0, seq = 0, sw = 0, sp = 0, sn = 0, ss = 0, sd = 0, sr = 0, i = 0;
    int ctrl = 0, lr = 0, lin = 0, lrel = 0;
    int sh = 1, mode = 0, per = 0, pi = 0;
    int cur = -1, curB = 8192, curE = -1, curD = -1;
};
struct Dmc { int en, loop, rate, ri, tm, out, addr, len, ca, cl, buf, shift, bits, sil, ie, irq; i64 disAt; int dsb; };
Chan P[2], T, N; Dmc D;
static Chan* ch[4] = {&P[0], &P[1], &T, &N};
int fc, fm, odd_, sm_dummy;
double ph = 0, sm = 0; int sn = 0; double smF = 0, fLp = 0;
int fIrq = 0, fInh = 0, fDly = 0, fNew = 0, fAck = 0, fClr = 0;

static const int LEN[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14, 12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const int MCH[4] = {0, 1, 2, 9}, PROG_[3] = {80, 80, 38}, DUTY[4] = {64, 96, 120, 159};
static const int NPN[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068},
    DRN[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54},
    NPP[16] = {4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708, 944, 1890, 3778},
    DRP[16] = {398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118, 98, 78, 66, 50};
static const int* NP_ = NPN; static const int* DR_ = DRN;
int reg = 0, SL = 262; static double CPL = 341.0 / 3, DOT = 3, FT_ = 16.64; double FT = 16.64; static int EDT = 86;
static double cpuHz = 1789773; static int F0 = 7457, F1 = 14913, F2 = 22371, F3 = 29829, F4 = 37281;
double cps = 40.58;
int outMode = 0; bool crushOn = false, swOn = true;
static float obuf[4096]; static int oi = 0;
static int dov[4] = {-1, -1, -1, -1};

// PPU
double pdot = 0; int vSetD = 0, vClrD = 0, nSet = 0, nOc = 0, sfD = 0;
static int K7 = 6, SK4 = 2, BD = 0, DE_SO = 0, DE_MD = 3, DE_VD = 3, DE_SI = 1;
static int lastD4014_dummy; static i64 lastD4014 = -9;
static int secSkip = 0, busV = 0, bLo = 0, bHi = 0, vPre = 0;
static int oaEv = 0; static double evNext = 0, rstNext = 1e9;
static int ey = 0, ex = 0, oddF = 0, bgLo = 0, bgHi = 0, atLo = 0, atHi = 0, latL = 0, latH = 0, ntL = 0, atL = 0, loL = 0, hiL = 0, dNA = 0, atA = 0, atS = 0, paA = 0;
static i64 rdAbs = -1000000000; static int rdAd = 0, hiA = 0;
static int mk = 0, mkP = -1, mkAt = 0, vP = -1, vPAt = 0;
static u8 sLo[64], sHi[64], sAt[64], sXc[64], REV[256];
static int sCnt = 0; static bool s0f = false;
static int mxM = 0, mxAt = 0, mxLo = 0, mxHi = 0;
static u8 sec[32], oamCr[32]; static int oamEn = 0;
static int oFz = 0, seA = 0, inRg = 0, cpDone = 0, cpBuf = 0, s0Add = 0, ovBug = 0, sCount = 0, s0Vis = 0, sp0N = 0, fcDone = 0, rdA = 0;
static i64 pRstUntil = 0;
static const u8 PWR_PAL[32] = {9, 1, 0, 1, 0, 2, 2, 13, 8, 16, 8, 36, 0, 0, 4, 44, 9, 1, 52, 3, 0, 4, 0, 20, 8, 58, 0, 2, 0, 32, 44, 8};
static inline int RSTC() { return reg ? 33132 : 29658; }

// interrupts
int stepN = 0; static int icN = 0, icI = 0, iPoll = 4, noInt = 0, lastOp = 0;

// mapper 1
static int m1s = 0, m1c = 0, m1ctl = 0x0c, m1c0 = 0, m1c1 = 0, m1p = 0, m1ls = -1, one = -1;

// mapper 90
struct Jy { int prg[4], cl[8], ch[8], nl[4], nh[4]; int mode, d001, d002, d003, src, dir, small, en, pre, cnt, xor_, m1, m2, test; };
static Jy jy; static bool jyCpu = false, jyWr = false; static int jy6 = -1; static int32_t jyP[4], jyC[8], jyN[4];

// mapper 5
struct M5A { int en, len, halt, cst, vol, env, ediv, estart, tm, tp, seq, duty; };
static int m5pm = 3, m5cm = 0, m5rb = 0, m5xm = 0, m5nt[4] = {0, 0, 0, 0}, m5ft = 0, m5fa = 0, m5hi = 0, m5last = 0, m5ms = -1, m5p1 = 0, m5p2 = 0, m5cmp = 0, m5ien = 0, m5pend = 0, m5in = 0, m5cnt = 0, m5ma = 0, m5mb = 0,
    m5se = 0, m5ss = 0, m5st = 0, m5sy = 0, m5s2 = 0, m5pcm = 0, m5pcmRd = 0, m5pcmIe = 0, m5pcmIrq = 0, m5fc = 0;
static u8 m5r[4]; static int32_t m5c[12], m5p[4]; static u8 m5ex[1024]; static M5A m5a[2];

// FDS
static bool fdsBiosOk = false; static std::vector<u8> fdsBios, fdsBiosRaw; bool fdsPatchOn = true;
static std::vector<std::vector<u8>> fdsSides, fdsRaw; static std::vector<int> fdsDirty;
struct FdsLic { bool has = false; std::vector<u8> q, orig; int o = 0; };
static std::vector<FdsLic> fdsLic;
static std::vector<u8> fdsPend; static bool fdsPendSet = false;
static int fdsIns = 1, fdsSide = 0;
static u8 fdsRam[32768];
static const int FDS_SPIN = 50000, FDS_BYTE = 149; static const double FDS_AMP = .18, FDS_MV[4] = {1, 2.0 / 3, .5, .4};
struct Fd { int rl, tc, tEn, tRep, tI, dI, io, dat, rdr, flag, irqEn, rd, crcEn, crcX, cw, scan, mOff, mir, ext, pos, gap, nr, spin, eoh, dly, crc, lw; };
struct Fsa { int on; u8 wv[64], md[32]; int vGain, vSpd, vInc, vOff, mGain, mSpd, mInc, mOff, freq, eDis, halt, mFreq, mHalt, mFC, mCnt, wAcc, mAcc, mAdr, mVol, wWr, eSpd, vT, mT, c16, cur; double fo; };
static Fd fd; static Fsa fsa;
static Fd fdNew() { Fd f{}; f.rd = 1; f.mOff = 1; f.nr = 1; f.dly = FDS_BYTE; return f; }
static Fsa fsa0() { Fsa x{}; x.vOff = 1; x.mOff = 1; x.mHalt = 1; x.eSpd = 0xe8; return x; }
static const u8 CRC_DUMMY = 0;

// EPSM
static const double EP_FS = 8e6 / 144;
struct Ep {
    u8 r[512]; int ad, o1, uh, ua, fh, fh3; double lp; int lfoOn; double lfoInc; double am, pm; int e3, ec, ch3;
    int32_t dt[24], mul[24], tl[24], ks[24], ar[24], am_[24], d1[24], d2[24], sl[24], rr[24], ph[24], env[24], st[24], key[24], inc[24], rks[24];
    int32_t fn[6], blk[6], fn3[3], blk3[3], fb[6], alg[6], lr[6], ams[6], pms[6]; double f0[6], f1[6];
    int32_t tp[3], tc[3], to[3]; int np, nc, ns, mix; int32_t vol[3]; int ep, ecn, estep, eshape, erise, ehold, elvl; double sacc;
    int32_t rk[6], rn[6]; double rt[6]; double rseed; double rhp;
};
static Ep* ep = nullptr;
int epMode = 0; static int epHdr = 0, epSeen = 0; int epOn = 0; static double epR = EP_FS / 1789773; double epVol = 1; static double epAc = 0, epM = 0; static int epN = 0; static double eLast = 0;

// movies
struct Tas { Movie m; int pos, cur, cur2; bool on; std::string shown; int hi; double hAt; int armed; int ci, pcmd; bool live2; };
static Tas* tas = nullptr; double tasOffset = -2.5; int tasRamMode = 0; static std::string tasLast;
static int latch2_dummy;

// forward declarations ---------------------------------------------------------------------------------
static int rd(int a); static void wr(int a, int d); static int rd0(int a); static int rd1(int a); static void wr1(int a, int d);
static void atick(); static void dmcDma(int a = -1); static void dmcGet(); static void dmcImplicit(); static int dmcFetch(int a);
static void ppuSync(); static void ppuRun(int tgt); static int ppuRd(int a); static void ppuWr(int a, int d); static int ppuR(int r); static void ppuW(int r, int d);
static bool rendNow(); static void incV();
static void apuInit(); static void apuW(int a, int d); static void qf(); static void hf(); static void dstep(); static void apuFrame(); static void aflush();
static void panic_(); static void midiInit_();
static int mmcPrg(int a); static int mmcChr(int a); static void mmcW(int a, int d); static void mmcClk();
static void m1reset(); static void m1w(int a, int d); static int m1prg(int a); static int m1chr(int a); static void m1map();
static void m63map(int a); static void m63w(int a);
static void jyUpd(); static void jyClk(); static void jyW(int a, int d); static void jyW5(int a, int d); static int jyLow(int a); static void jyReset();
static int jyNtRd(int a); static void jyNtWr(int a, int d);
static void m5upd(); static int m5chr(int a); static int m5NtRd(int a); static void m5NtWr(int a, int d); static void m5Line(int sl); static int m5Rd(int a); static void m5Wr(int a, int d); static void m5clk(); static int m5v(); static void m5Reset(); static void m5irqU();
static int fdsRd(int a); static void fdsWr(int a, int d); static void faClock(); static void fdsTick(int c); static void fdsReset(); static void fdsIrq();
static void epReset(); static void epPort(int p, int v); static void epUni(int d); static void epWrite(int a, int d); static void epCh(int c); static double epGen(); static void epUpd();
static void deReset(); static void sprEv(int x, int y); static void sprLd(int k, int y, bool pre); static void deSpritesB(int L); static void oamCorr(int a, int b, int cur);
static void tasHalf(); static void tasTick(); static void tasEnter(int i, bool late);
static void reset_(bool clearSram); static void setRegionImpl(int r); static double outRate = 0;
static void intClr();

} // namespace nes
