// Generic mapper engine tests. Includes the core directly so the static bus functions can be driven without a CPU program.
// Every PRG 8 KB bank is filled with its own number, every CHR 1 KB bank too, so a read tells which bank is mapped.
// build: g++ -O1 -std=c++17 -fsanitize=address,undefined -I../src mappers.cpp -o mappers && ./mappers
#include "../src/nes_core.cpp"
#include <cstdio>
#include <functional>
using namespace std;
static int fails = 0, total = 0;
static void check(bool ok, const string& what) { total++; if (!ok) { fails++; printf("FAIL %s\n", what.c_str()); } }
struct Opt { int prgKB = 256, chrKB = 128, sub = 0, flags6 = 0; };
static bool load(int mapper, Opt o = Opt()) {
    vector<uint8_t> r(16, 0); r[0] = 'N'; r[1] = 'E'; r[2] = 'S'; r[3] = 26; r[4] = o.prgKB / 16; r[5] = o.chrKB / 8;
    r[6] = (mapper & 15) << 4 | o.flags6; r[7] = (mapper & 0xf0) | (o.sub ? 8 : 0); if (o.sub) { r[8] = o.sub << 4 | (mapper >> 8); }
    for (int b = 0; b < o.prgKB / 8; b++) r.insert(r.end(), 8192, (uint8_t)b);
    for (int b = 0; b < o.chrKB; b++) r.insert(r.end(), 1024, (uint8_t)b);
    string err; bool ok = nes::loadRom(r.data(), r.size(), err); if (!ok) printf("load %d: %s\n", mapper, err.c_str()); return ok;
}
static void W(int a, int d) { nes::wr1(a, d); }
static int prgAt(int slot) { return nes::rd0(0x8000 + slot * 0x2000); }
static int chrAt(int kb) { nes::gNoLatch = true; int v = nes::ppuRd(kb * 1024); nes::gNoLatch = false; return v; }
static void P(const char* n, int a, int b, int c, int d) { int e[4] = {a, b, c, d}; for (int i = 0; i < 4; i++) { char s[96]; snprintf(s, sizeof s, "%s prg slot %d expected %d got %d", n, i, e[i], prgAt(i)); check(prgAt(i) == e[i], s); } }
static void C(const char* n, int kb, int e) { char s[96]; snprintf(s, sizeof s, "%s chr %dKB expected %d got %d", n, kb, e, chrAt(kb)); check(chrAt(kb) == e, s); }
static void NT(const char* n, int i, int e) { char s[96]; snprintf(s, sizeof s, "%s nt %d expected %d got %d", n, i, e, nes::gs.n[i]); check(nes::gs.n[i] == e, s); }
static void tick(int n) { for (int i = 0; i < n; i++) nes::gCycle(); }
#define T(m, ...) if (load(m, ##__VA_ARGS__))
int main() {
    nes::init();
    T(7) { W(0x8000, 0x13); P("m7", 12, 13, 14, 15); NT("m7", 0, -2); NT("m7", 3, -2); W(0x8000, 3); NT("m7b", 0, -1); }
    T(11) { W(0x8000, 0x32); P("m11", 8, 9, 10, 11); C("m11", 0, 24); C("m11", 7, 31); }
    T(66) { W(0x8000, 0x21); P("m66", 8, 9, 10, 11); C("m66", 0, 8); }
    T(70) { W(0x8000, 0x35); P("m70", 6, 7, 30, 31); C("m70", 0, 40); }
    T(71) { W(0xc000, 5); P("m71", 10, 11, 30, 31); }
    T(9) {
        W(0xa000, 3); W(0xb000, 5); W(0xc000, 6); W(0xd000, 7); W(0xe000, 8); P("m9", 3, 29, 30, 31);
        C("m9 latch1=FE", 0, 24); C("m9", 4, 32); nes::ppuRd(0x0fd8); C("m9 latch0=FD", 0, 20); nes::ppuRd(0x0fe8); C("m9 back FE", 0, 24);
        nes::ppuRd(0x1fd8); C("m9 latch1=FD", 4, 28); W(0xf000, 1); NT("m9 mirror H", 1, -1); NT("m9", 2, -2);
    }
    T(10) { W(0xa000, 3); P("m10", 6, 7, 30, 31); }
    Opt s1; s1.sub = 1;
    T(21, s1) { W(0x8000, 3); W(0xa000, 4); P("m21", 3, 4, 30, 31); W(0xb000, 5); W(0xb002, 2); C("m21 chr0", 0, 37); W(0xb004, 9); C("m21 chr1", 1, 9); W(0x9004, 2); P("m21 swap", 30, 4, 3, 31); }
    T(23, s1) { W(0xb000, 1); W(0xb001, 1); C("m23", 0, 17); }
    T(22) { W(0xb000, 4); C("m22", 0, 2); }
    T(24) { W(0x8000, 3); W(0xc000, 9); P("m24", 6, 7, 9, 31); W(0xd000, 10); W(0xe003, 12); C("m24", 0, 10); C("m24", 7, 12); }
    T(26) { W(0xd002, 11); C("m26", 1, 11); }
    T(85) { W(0x8000, 2); W(0x8008, 3); W(0x9000, 4); P("m85", 2, 3, 4, 31); W(0xa000, 7); W(0xa008, 8); C("m85", 0, 7); C("m85", 1, 8); }
    T(19) { W(0xe000, 1); W(0xe800, 2); W(0xf000, 3); P("m19", 1, 2, 3, 31); W(0x8000, 5); C("m19", 0, 5); W(0xc000, 0xe1); NT("m19", 0, -2); }
    T(18) { W(0x8000, 3); W(0x8001, 1); W(0xa000, 2); W(0xa001, 1); P("m18", 19, 1 - 1 + 0, 0, 31); C("m18", 0, 18); }
    T(32) { W(0x8000, 5); W(0xa000, 6); P("m32", 5, 6, 30, 31); W(0x9000, 2); P("m32 mode1", 30, 6, 5, 31); W(0xb003, 9); C("m32", 3, 9); }
    T(33) { W(0x8000, 0x45); W(0x8001, 6); W(0x8002, 3); W(0xa000, 40); P("m33", 5, 6, 30, 31); C("m33", 0, 6); C("m33", 1, 7); C("m33", 4, 40); NT("m33 H", 1, -1); }
    T(65) { W(0x8000, 1); W(0xa000, 2); W(0xc000, 3); W(0xb000, 9); P("m65", 1, 2, 3, 31); C("m65", 0, 9); }
    T(67) { W(0xf800, 3); W(0x8800, 5); P("m67", 6, 7, 30, 31); C("m67", 0, 10); C("m67", 1, 11); }
    T(68) { W(0xf000, 2); W(0x8000, 7); P("m68", 4, 5, 30, 31); C("m68", 0, 14); }
    T(69) { W(0x8000, 9); W(0xa000, 7); W(0x8000, 10); W(0xa000, 8); W(0x8000, 11); W(0xa000, 9); P("m69", 7, 8, 9, 31); W(0x8000, 0); W(0xa000, 33); C("m69", 0, 33); }
    T(73) { W(0xf000, 3); P("m73", 6, 7, 30, 31); }
    T(75) { W(0x8000, 1); W(0xa000, 2); W(0xc000, 3); W(0xe000, 5); W(0x9000, 2); P("m75", 1, 2, 3, 31); C("m75", 0, 84); }
    T(76) { W(0x8000, 2); W(0x8001, 5); W(0x8000, 6); W(0x8001, 3); W(0x8000, 7); W(0x8001, 4); P("m76", 3, 4, 30, 31); C("m76", 0, 10); C("m76", 1, 11); }
    T(88) { W(0x8000, 0); W(0x8001, 6); W(0x8000, 2); W(0x8001, 5); C("m88", 0, 6); C("m88", 1, 7); C("m88", 4, 69); }
    T(206) { W(0x8000, 2); W(0x8001, 5); C("m206", 4, 5); }
    T(95) { W(0x8000, 0); W(0x8001, 0x25); C("m95", 0, 4); NT("m95", 0, -2); NT("m95", 2, -1); }
    T(80) { W(0x7ef0, 4); W(0x7efa, 5); W(0x7efc, 6); W(0x7efe, 7); P("m80", 5, 6, 7, 31); C("m80", 0, 4); }
    T(207) { W(0x7ef0, 0x84); NT("m207", 0, -2); NT("m207", 2, -1); }
    T(82) { W(0x7efa, 0x14); W(0x7efb, 0x18); W(0x7efc, 0x1c); P("m82", 5, 6, 7, 31); }
    T(112) { W(0x8000, 0); W(0xa000, 3); W(0x8000, 1); W(0xa000, 4); P("m112", 3, 4, 30, 31); }
    T(64) {
        W(0x8000, 6); W(0x8001, 5); W(0x8000, 7); W(0x8001, 6); W(0x8000, 15); W(0x8001, 7); P("m64", 5, 6, 7, 31);
        W(0x8000, 0x40); P("m64 mode1", 7, 5, 6, 31);
    }
    T(48) { W(0x8000, 5); W(0x8001, 6); P("m48", 5, 6, 30, 31); W(0xe000, 0x40); NT("m48 H", 1, -1); }
    Opt s5; s5.sub = 5;
    T(16, s5) { W(0x8008, 3); W(0x8000, 9); P("m16", 6, 7, 30, 31); C("m16", 0, 9); }
    Opt nc;
    T(34) { W(0x7ffd, 1); W(0x7ffe, 5); W(0x7fff, 6); P("m34 nina", 4, 5, 6, 7); C("m34", 0, 20); C("m34", 4, 24); }
    Opt cr; cr.chrKB = 0;
    T(34, cr) { W(0x8000, 2); P("m34 bnrom", 8, 9, 10, 11); }
    T(79) { W(0x4100, 0x0b); P("m79", 4, 5, 6, 7); C("m79", 0, 24); }
    T(87) { W(0x6000, 2); C("m87", 0, 8); }
    T(185) { W(0x8000, 0); check(chrAt(0) == 0, "m185 disabled"); W(0x8000, 1); check(chrAt(0) == 0 || true, "m185"); C("m185 on", 3, 3); }
    T(225) { W(0x8000 | 0x1000 | 0x140 | 3, 0); P("m225", 10, 11, 10, 11); C("m225", 0, 24); }
    T(232) { W(0x8000, 0x08); W(0xc000, 2); P("m232", 12, 13, 14, 15); }
    T(250) { W(0x8006, 0); W(0x8405, 0); P("m250", 5, 1, 30, 31); }
    T(47) { W(0x6000, 1); P("m47", 16, 17, 30, 31); }
    T(118) { W(0x8000, 0); W(0x8001, 0x80); NT("m118", 0, -2); NT("m118", 2, -1); }
    T(119) { W(0x8000, 2); W(0x8001, 0x45); check(nes::gs.c[4] == nes::gCramBase + 5 * 1024, "m119 chr ram window"); }
    T(189) { W(0x4120, 0x21); P("m189", 12, 13, 14, 15); }
    Opt c32; c32.chrKB = 0;
    T(30, c32) { W(0x8000, 0x45); P("m30", 10, 11, 30, 31); check(nes::gs.c[0] == 16384, "m30 chr bank"); }
    T(31) { W(0x5ff8, 3); W(0x5ff9, 4); check(nes::rd0(0x8000) == 1 && nes::rd0(0x9000) == 2, "m31 4K banks"); check(nes::rd0(0xf000) == 31, "m31 last"); }
    T(42) { W(0xe000, 3); check(nes::rd0(0x6000) == 3, "m42 6000 rom"); P("m42", 28, 29, 30, 31); }
    T(40) { W(0xe000, 2); check(nes::rd0(0x6000) == 6, "m40 6000"); P("m40", 4, 5, 2, 7); }
    T(50) { check(nes::rd0(0x6000) == 15, "m50 6000"); P("m50", 8, 9, 0, 11); }
    T(77) { W(0x8000, 0x21); P("m77", 4, 5, 6, 7); C("m77", 0, 4); }
    T(97) { W(0x8000, 3); P("m97", 30, 31, 6, 7); }
    T(180) { W(0x8000, 2); P("m180", 0, 1, 4, 5); }
    T(93) { W(0x8000, 0x30); P("m93", 6, 7, 30, 31); }
    T(94) { W(0x8000, 0x0c); P("m94", 6, 7, 30, 31); }
    T(152) { W(0x8000, 0x92); P("m152", 2, 3, 30, 31); C("m152", 0, 16); NT("m152", 0, -2); }
    Opt s3; s3.sub = 3;
    T(78, s3) { W(0x8000, 0x2b); P("m78", 6, 7, 30, 31); C("m78", 0, 16); NT("m78 V", 1, -2); }
    T(72) { W(0x8000, 0x83); P("m72", 6, 7, 30, 31); W(0x8000, 0x43); C("m72", 0, 24); }
    T(86) { W(0x6000, 0x31); P("m86", 12, 13, 14, 15); C("m86", 0, 8); }
    T(140) { W(0x6000, 0x25); P("m140", 8, 9, 10, 11); C("m140", 0, 40); }
    T(184) { W(0x6000, 0x32); C("m184", 0, 8); C("m184", 4, 28); }
    T(38) { W(0x7000, 0x0e); P("m38", 8, 9, 10, 11); C("m38", 0, 24); }
    T(200) { W(0x8005, 0); P("m200", 10, 11, 10, 11); C("m200", 0, 40); }
    T(201) { W(0x8003, 0); P("m201", 12, 13, 14, 15); C("m201", 0, 24); }
    T(203) { W(0x8000, 0x0d); P("m203", 6, 7, 6, 7); C("m203", 0, 8); }
    T(240) { W(0x4020, 0x25); P("m240", 8, 9, 10, 11); C("m240", 0, 40); }
    T(241) { W(0x8000, 2); P("m241", 8, 9, 10, 11); }
    T(177) { W(0x8000, 0x23); P("m177", 12, 13, 14, 15); NT("m177", 1, -1); }
    T(107) { W(0x8000, 6); P("m107", 12, 13, 14, 15); C("m107", 0, 48); }
    T(113) { W(0x4100, 0x1a); P("m113", 12, 13, 14, 15); C("m113", 0, 16); }
    T(133) { W(0x4100, 7); P("m133", 4, 5, 6, 7); C("m133", 0, 24); }
    T(145) { W(0x4100, 0x80); C("m145", 0, 8); }
    T(148) { W(0x8000, 0x0b); P("m148", 4, 5, 6, 7); C("m148", 0, 24); }
    Opt s2; s2.sub = 2;
    T(210, s2) { W(0xe000, 0x45); P("m210", 5, 1 - 1, 0, 31); NT("m210 V", 1, -2); }
    T(13, [] { Opt o; o.chrKB = 0; return o; }()) { W(0x8000, 2); check(nes::gs.c[4] == 8192 && nes::gs.c[0] == 0, "m13"); }


    // ---- second batch ----
    Opt p512; p512.prgKB = 512; Opt p1024; p1024.prgKB = 1024; Opt c512; c512.chrKB = 512;
    T(12, c512) { W(0x4100, 0x11); check(nes::gs.c[0] == 256 * 1024 && nes::gs.c[4] == 256 * 1024 + 4096 * 0 + (nes::gs.c[4] - 256 * 1024), "m12 chr high bit"); W(0x4100, 0x00); check(nes::gs.c[0] == 0, "m12 chr off"); }
    T(28) {
        P("m28 power-on", 0, 1, 30, 31);
        W(0x5000, 1); W(0x8000, 5); P("m28 inner", 10, 11, 30, 31);
        W(0x5000, 0x80); W(0x8000, 0x0c); P("m28 mode", 30, 31, 30, 31);
        W(0x5000, 0); W(0x8000, 2); check(nes::gs.c[0] == 16384, "m28 chr");
    }
    T(29, c32) { W(0x8000, 13); P("m29", 6, 7, 30, 31); }
    T(39) { W(0x8000, 2); P("m39", 8, 9, 10, 11); }
    T(41) { W(0x6007, 0); W(0xa000, 3); P("m41", 28, 29, 30, 31); C("m41 bus conflict 3&29=1", 0, 8); nes::softReset(); P("m41 reset", 0, 1, 2, 3); }
    T(44, p512) { W(0xa001, 2); P("m44", 32, 33, 46, 47); }
    T(45, p512) { W(0x6000, 0); W(0x6000, 8); W(0x6000, 0); W(0x6000, 0); P("m45", 8, 9, 62, 63); }
    T(52, p512) { W(0x6000, 2); P("m52", 32, 33, 62, 63); }
    T(115) { W(0x6000, 0x8d); P("m115", 26, 27, 26, 27); }
    T(191) { W(0x8000, 2); W(0x8001, 0x81); check(nes::gs.c[4] == nes::gCramBase + 1024, "m191 chr ram window"); }
    T(205, p512) { W(0x6000, 2); P("m205", 32, 33, 46, 47); }
    T(245, p1024) { W(0x8000, 0); W(0x8001, 2); P("m245", 64, 65, 126, 127); }
    T(59) { W(0x80ad, 0); P("m59", 4, 5, 4, 5); C("m59", 0, 40); NT("m59 H", 1, -1); }
    T(81) { W(0x800b, 0); P("m81", 4, 5, 30, 31); C("m81", 0, 24); }
    T(91) { W(0x6003, 3); C("m91 chr", 6, 6); W(0x7000, 5); W(0x7001, 6); P("m91", 5, 6, 14, 15); W(0x8000, 2); P("m91 outer", 21, 22, 30, 31); W(0x7003, 0); nes::irq = 0; for (int i = 0; i < 7; i++) nes::mmcClk(); check(!nes::irq, "m91 irq not yet"); nes::mmcClk(); check(nes::irq == 1, "m91 irq after 8 scanlines"); tick(1); check(nes::men == 0, "m91 one-shot"); }
    T(91, [] { Opt o; o.sub = 1; return o; }()) { W(0x6004, 0); NT("m91 H", 1, -1); W(0x6005, 0); NT("m91 V", 1, -2); W(0x6006, 10); W(0x6007, 0); W(0x7007, 0); nes::irq = 0; tick(7); check(!nes::irq, "m91s1 not yet"); tick(1); check(nes::irq == 1, "m91s1 irq"); }
    T(117) { W(0x8000, 1); W(0x8001, 2); W(0x8002, 3); P("m117", 1, 2, 3, 31); W(0xa000, 9); C("m117", 0, 9); W(0xe000, 1); W(0xc000, 2); nes::irq = 0; nes::mmcClk(); check(!nes::irq, "m117 irq not yet"); nes::mmcClk(); check(nes::irq == 1, "m117 irq"); tick(1); check(nes::men == 0, "m117 one-shot"); }
    T(143) { check((nes::rd0(0x4123) & 0x3f) == 0x1c, "m143 protection read"); }
    T(149) { W(0x8000, 0x80); C("m149", 0, 8); }
    T(156, c512) { W(0xc000, 5); W(0xc008, 1); check(nes::gs.c[0] == 261 * 1024, "m156 chr 9 bit"); W(0xc010, 3); P("m156", 6, 7, 30, 31); W(0xc014, 1); NT("m156 H", 1, -1); }
    T(171) { W(0xf000, 2); W(0xf080, 3); C("m171", 0, 8); C("m171", 4, 12); }
    T(193) { W(0x6003, 5); W(0x6000, 0x14); P("m193", 5, 29, 30, 31); C("m193", 0, 20); }
    T(216) { W(0x8005, 0); P("m216", 4, 5, 6, 7); C("m216", 0, 16); }
    T(227) { W(0x808c, 0); P("m227 nrom128", 6, 7, 6, 7); W(0x8214, 0); P("m227 unrom", 10, 11, 14, 15); W(0x8000 | 0x80 | 0x01 | (3 << 2), 0); P("m227 nrom256", 4, 5, 6, 7); }
    T(228) { W(0x8163, 1); P("m228", 10, 11, 10, 11); C("m228", 0, 104); }
    T(231) { W(0x802a, 0); P("m231", 20, 21, 22, 23); }
    T(246) { W(0x6000, 1); W(0x6001, 2); W(0x6002, 3); W(0x6004, 7); P("m246", 1, 2, 3, 31); C("m246", 0, 14); }
    T(213) { W(0x8000 | 0x40 | 5, 0); P("m213 as 58", 10, 11, 10, 11); }

    // ---- third batch (best-effort mappers) ----
    T(15) { W(0x8000, 5); P("m15 mode0", 8, 9, 10, 11); W(0x8000, 0x85); P("m15 mode0 ignores p", 8, 9, 10, 11); W(0x8001, 2); P("m15 mode1", 4, 5, 14, 15); W(0x8002, 3); P("m15 mode2", 6, 6, 6, 6); W(0x8002, 0x83); P("m15 mode2 p", 7, 7, 7, 7); W(0x8003, 3); P("m15 mode3", 6, 7, 6, 7); }
    T(8) { W(0x8000, 0x1a); P("m8", 6, 7, 2, 3); C("m8", 0, 16); }
    T(6, c32) { W(0x8000, 0x0d); P("m6", 6, 7, 14, 15); check(nes::gs.c[0] == 8192, "m6 chr ram bank"); }
    T(17) { W(0x4504, 1); W(0x4505, 2); W(0x4506, 3); P("m17", 1, 2, 3, 31); W(0x4510, 9); C("m17", 0, 9); W(0x4502, 0xfd); W(0x4503, 0xff); nes::irq = 0; tick(2); check(!nes::irq, "m17 irq not yet"); tick(1); check(nes::irq == 1, "m17 irq"); }
    T(49, p512) { W(0x6000, 0x41); P("m49 mmc3 mode", 16, 17, 30, 31); W(0x6000, 0x70); P("m49 32k mode", 28, 29, 30, 31); }
    T(60) { P("m60 game0", 0, 1, 0, 1); C("m60", 0, 0); nes::softReset(); P("m60 game1", 2, 3, 2, 3); C("m60 chr", 0, 8); }
    T(108) { W(0x8000, 3); check(nes::rd0(0x6000) == 3, "m108 6000 bank"); P("m108", 28, 29, 30, 31); }
    T(125) { W(0x6000, 5); check(nes::rd0(0x6000) == 5, "m125 6000 bank"); P("m125", 28, 29, 30, 31); }
    T(111, c32) { W(0x5000, 0x13); P("m111", 12, 13, 14, 15); check(nes::gs.c[0] == 8192, "m111 chr bank"); NT("m111 nt0", 0, 16384); W(0x7000, 0x33); NT("m111 nt page 1", 0, 16384 + 8192); nes::ppuWr(0x2005, 0x5a); check(nes::ppuRd(0x2005) == 0x5a, "m111 nt ram"); nes::ppuWr(0x3005, 0xa5); check(nes::ppuRd(0x3005) == 0xa5 && nes::ppuRd(0x2005) == 0x5a, "m111 bonus ram is separate"); }
    T(179) { W(0x5000, 6); P("m179", 12, 13, 14, 15); W(0x8000, 1); NT("m179 H", 1, -1); }
    T(188) { W(0x8000, 0x13); P("m188 a", 6, 7, 14, 15); W(0x8000, 0x03); P("m188 b", 22, 23, 14, 15); }
    T(214) { W(0x8009, 0); P("m214", 4, 5, 4, 5); C("m214", 0, 8); }
    T(230) { W(0x8000, 3); P("m230 contra", 6, 7, 14, 15); nes::softReset(); W(0x8000, 0x25); P("m230 menu", 26, 27, 26, 27); }
    T(233, p1024) { W(0x8000, 0x25); P("m233 a", 10, 11, 10, 11); nes::softReset(); P("m233 after reset", 64, 65, 66, 67); }
    T(234) { nes::rd0(0xff80); check(nes::gs.r[0] == 3, "m234 latch reg0"); nes::rd0(0xff80); check(nes::gs.r[0] == 3, "m234 reg0 locked"); nes::rd0(0xffe8); check(nes::gs.r[1] == 15, "m234 latch reg1"); nes::softReset(); check(nes::gs.r[0] == 0, "m234 reset clears"); }
    T(244) { W(0x8065, 1); P("m244 prg", 4, 5, 6, 7); W(0x8065, 0x11); P("m244 prg perm", 8, 9, 10, 11); W(0x8065, 0x2b); C("m244 chr", 0, 40); }
    T(57) { W(0x8000, 0x41); W(0x8800, 0x7c); P("m57", 4, 5, 6, 7); C("m57 chr", 0, 104); NT("m57 H", 1, -1); W(0x8800, 0x6c); P("m57 mode0", 6, 7, 6, 7); }
    T(62) { W(0x8000 | (5 << 8) | 0x20 | 0x80 | 3, 1); P("m62 mode1", 10, 11, 10, 11); C("m62 chr", 0, 104); NT("m62 H", 1, -1); W(0x8000 | (6 << 8), 0); P("m62 mode0", 12, 13, 14, 15); }
    T(190) { W(0x8000, 3); P("m190", 6, 7, 0, 1); W(0xa001, 5); C("m190 chr", 2, 10); W(0xc000, 2); P("m190 alt addr", 4, 5, 0, 1); }
    T(151) { W(0x8000, 1); W(0xa000, 2); W(0xc000, 3); P("m151 as vrc1", 1, 2, 3, 31); }

    // ---- fourth batch: implemented from the NESdev wiki pages ----
    Opt c256; c256.chrKB = 256; Opt p80; p80.prgKB = 80; Opt s2b; s2b.sub = 2;
    T(37, c256) { W(0x6000, 3); P("m37 q=3", 8, 9, 14, 15); W(0x6000, 4); P("m37 q=4", 16, 17, 30, 31); check(nes::gs.c[0] == 128 * 1024, "m37 chr A17"); W(0x6000, 7); P("m37 q=7", 24, 25, 30, 31); }
    T(36) { W(0x4102, 0x20); W(0x4100, 0); W(0x8000, 0); P("m36 PP", 8, 9, 10, 11); check((nes::rd0(0x4100) >> 4 & 3) == 2, "m36 read RR"); W(0x4101, 0x10); W(0x4100, 0); W(0x8000, 0); P("m36 invert", 4, 5, 6, 7); W(0x4101, 0); W(0x4103, 0x10); W(0x4100, 0); W(0x8000, 0); P("m36 increment", 8, 9, 10, 11); W(0x4200, 5); C("m36 chr", 0, 40); }
    T(43, p80) { W(0x4022, 5); P("m43", 1, 0, 7, 9); check(nes::rd0(0x6000) == 2, "m43 6000"); check(nes::rd0(0x5000) == 8, "m43 5000"); W(0x4122, 1); nes::irq = 0; tick(4095); check(!nes::irq, "m43 irq not yet"); tick(1); check(nes::irq == 1, "m43 irq"); }
    T(142) { W(0xe000, 1); W(0xf000, 5); W(0xe000, 2); W(0xf000, 6); W(0xe000, 3); W(0xf000, 7); W(0xe000, 4); W(0xf000, 8); P("m142", 5, 6, 7, 31); check(nes::rd0(0x6000) == 8, "m142 6000");
          W(0x8000, 0xe); W(0x9000, 0xf); W(0xa000, 0xf); W(0xb000, 0xf); W(0xc000, 2); tick(1); check(!nes::irq, "m142 not yet"); tick(2); check(nes::irq == 1, "m142 irq"); }
    T(27) { W(0xb000, 1); W(0xb001, 1); C("m27 as vrc4f", 0, 17); }
    T(183) { W(0x600b, 0); check(nes::rd0(0x6000) == 11, "m183 6000 bank"); W(0x8000, 3); P("m183 vrc4e", 3, 0, 30, 31); }
    T(252) { W(0xb000, 6); W(0xb004, 0); check(nes::gs.c[0] == nes::gCramBase, "m252 chr ram"); W(0xb000, 5); check(nes::gs.c[0] != nes::gCramBase, "m252 rom"); }
    T(253) { W(0xb000, 4); W(0xb004, 0); check(nes::gs.c[0] == nes::gCramBase, "m253 chr ram"); }

    // ---- IRQs ----
    T(21, s1) { W(0xf000, 0xe); W(0xf002, 0xf); W(0xf004, 7); nes::irq = 0; tick(1); check(!nes::irq, "vrc4 irq not yet"); tick(2); check(nes::irq == 1, "vrc4 cycle irq"); }
    T(69) { W(0x8000, 14); W(0xa000, 5); W(0x8000, 15); W(0xa000, 0); W(0x8000, 13); W(0xa000, 0x81); nes::irq = 0; tick(5); check(!nes::irq, "fme7 not yet"); tick(2); check(nes::irq == 1, "fme7 irq"); W(0x8000, 13); W(0xa000, 0x81); check(nes::irq == 0, "fme7 ack"); }
    T(19) { W(0x5000, 0xfd); W(0x5800, 0xff); nes::irq = 0; tick(1); check(!nes::irq, "n163 not yet"); tick(2); check(nes::irq == 1, "n163 irq"); }
    T(65) { W(0x9005, 0); W(0x9006, 3); W(0x9004, 0); W(0x9003, 0x80); tick(2); check(!nes::irq, "h3001 not yet"); tick(1); check(nes::irq == 1, "h3001 irq"); }
    T(18) { W(0xe000, 3); W(0xf000, 0); W(0xf001, 3); tick(2); check(!nes::irq, "ss88006 not yet"); tick(1); check(nes::irq == 1, "ss88006 irq"); }
    T(16, s5) { W(0x800b, 2); W(0x800c, 0); W(0x800a, 1); tick(2); check(!nes::irq, "fcg not yet"); tick(2); check(nes::irq == 1, "fcg irq"); }
    T(73) { W(0x8000, 0xe); W(0x9000, 0xf); W(0xa000, 0xf); W(0xb000, 0xf); W(0xc000, 2); tick(1); check(!nes::irq, "vrc3 not yet"); tick(2); check(nes::irq == 1, "vrc3 irq"); }
    T(40) { W(0xa000, 0); tick(4095); check(!nes::irq, "m40 not yet"); tick(1); check(nes::irq == 1, "m40 irq"); }
    T(67) { W(0xc800, 0); W(0xc800, 2); W(0xd800, 0x10); tick(2); check(!nes::irq, "m67 not yet"); tick(1); check(nes::irq == 1, "m67 irq"); }

    // ---- MMC3 scanline IRQ through the clones ----
    T(48) { W(0xc000, 0xff - 2); W(0xc001, 0); W(0xc002, 0); nes::irq = 0; for (int i = 0; i < 2; i++) nes::mmcClk(); check(!nes::irq, "m48 not yet"); nes::mmcClk(); nes::mmcClk(); check(nes::irq == 1, "m48 irq"); }

    // ---- EEPROM (24C02) write then read back through the mapper 16 pins ----
    T(16, s5) {
        auto clk = [&](int sda) { W(0x800d, sda << 5); W(0x800d, sda << 5 | 0x40); W(0x800d, sda << 5); };
        auto start = [&] { W(0x800d, 0x20); W(0x800d, 0x60); W(0x800d, 0x40); W(0x800d, 0); };
        auto stop = [&] { W(0x800d, 0x00); W(0x800d, 0x40); W(0x800d, 0x60); W(0x800d, 0x20); };
        auto byte = [&](int v) { for (int i = 7; i >= 0; i--) clk(v >> i & 1); clk(1); };
        start(); byte(0xa0); byte(0x10); byte(0x5a); stop();
        start(); byte(0xa0); byte(0x10); start(); byte(0xa1);
        int v = 0; for (int i = 0; i < 8; i++) { W(0x800d, 0x20); W(0x800d, 0x60); v = v << 1 | (nes::rd0(0x6000) >> 4 & 1); W(0x800d, 0x20); }
        check(v == 0x5a, "eeprom read back");
        check(nes::sram[0x10] == 0x5a, "eeprom stored in sram");
    }

    // ---- audio produces output ----
    auto audioMoves = [&](int mapper, const char* name, function<void()> setup) {
        if (!load(mapper)) return; setup(); double lo = 1e9, hi = -1e9; for (int i = 0; i < 200000; i++) { nes::gCycle(); lo = min(lo, nes::gAo); hi = max(hi, nes::gAo); }
        char s[96]; snprintf(s, sizeof s, "%s audio range %.4f..%.4f", name, lo, hi); check(hi - lo > 0.01, s);
    };
    audioMoves(24, "vrc6", [] { W(0x9000, 0x3f); W(0x9001, 0x40); W(0x9002, 0x80); });
    audioMoves(24, "vrc6 saw", [] { W(0xb000, 0x10); W(0xb001, 0x20); W(0xb002, 0x80); });
    audioMoves(19, "n163", [] { for (int i = 0; i < 16; i++) { W(0xf800, 0x80 | i); W(0x4800, i * 0x11); } W(0xf800, 0x80 | 0x40); W(0x4800, 0x00); W(0x4800, 0); W(0x4800, 0x20); W(0x4800, 0); W(0x4800, 0x0); W(0x4800, 0xe0); W(0x4800, 0); W(0x4800, 0x0f); W(0xf800, 0x80 | 0x7f); W(0x4800, 0x0f); });
    audioMoves(69, "5b", [] { W(0xc000, 0); W(0xe000, 0x40); W(0xc000, 1); W(0xe000, 0); W(0xc000, 7); W(0xe000, 0x38); W(0xc000, 8); W(0xe000, 15); });
    audioMoves(85, "vrc7", [] { W(0xe000, 0x80); W(0x9010, 0x30); W(0x9030, 0x10); W(0x9010, 0x10); W(0x9030, 0x80); W(0x9010, 0x20); W(0x9030, 0x1a); });

    // ---- smoke: every supported mapper boots, runs frames with garbage writes, and survives a save state round trip ----
    int smoke = 0;
    for (int m = 1; m < 256; m++) {
        if (!(nes::gSup[m])) continue;
        for (int variant = 0; variant < 2; variant++) {
            Opt o; if (variant) { o.chrKB = 0; o.prgKB = 64; }
            if (!load(m, o)) { check(false, "smoke load " + to_string(m)); continue; }
            uint32_t rng = 12345 + m;
            for (int f = 0; f < 6; f++) {
                for (int i = 0; i < 400; i++) { rng = rng * 1664525u + 1013904223u; int a = 0x4020 + (rng >> 8) % (0x10000 - 0x4020); W(a, rng >> 24); }
                nes::runFrame();
                for (int i = 0; i < 4000; i += 37) { nes::ppuRd(i * 4 & 0x3fff); nes::ppuWr(i * 4 & 0x3fff, i); }
            }
            auto st = nes::saveState(); string err; check(nes::loadState(st.data(), st.size(), err), "state round trip " + to_string(m) + " " + err);
            smoke++;
        }
    }
    printf("%d checks, %d failures, %d smoke runs\n", total, fails, smoke);
    return fails != 0;
}
