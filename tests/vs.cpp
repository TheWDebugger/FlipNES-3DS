// Vs. System tests. Includes the core directly so the bus functions can be driven without a CPU program.
// build: g++ -O1 -std=c++17 -fsanitize=address,undefined -I../src vs.cpp -o vs && ./vs
#include "../src/nes_core.cpp"
#include <cstdio>
using namespace std;
static int fails = 0, total = 0;
static void check(bool ok, const string& what) { total++; if (!ok) { fails++; printf("FAIL %s\n", what.c_str()); } }
struct H { int mapper = 0, prgKB = 32, chrKB = 8; bool vs = true, nes2 = false; int ppu = 0, hw = 0, dev = 0; };
static bool load(H h, string* errOut = nullptr) {
    vector<uint8_t> r(16, 0); r[0] = 'N'; r[1] = 'E'; r[2] = 'S'; r[3] = 26; r[4] = h.prgKB / 16; r[5] = h.chrKB / 8;
    r[6] = (h.mapper & 15) << 4; r[7] = (h.mapper & 0xf0) | (h.vs ? 1 : 0) | (h.nes2 ? 8 : 0);
    if (h.nes2) { r[13] = h.hw << 4 | h.ppu; r[15] = h.dev; }
    for (int b = 0; b < h.prgKB / 8; b++) r.insert(r.end(), 8192, (uint8_t)b);
    for (int b = 0; b < h.chrKB; b++) r.insert(r.end(), 1024, (uint8_t)b);
    string err; bool ok = nes::loadRom(r.data(), r.size(), err); if (errOut) *errOut = err; return ok;
}
static int rd(int a) { return nes::rd0(a); }
static void W(int a, int d) { nes::wr1(a, d); }
static void latchPads() { W(0x4016, 1); W(0x4016, 0); }
int main() {
    nes::init();
    // ---- detection ----
    nes::vsNameHint("");
    check(load(H()) && nes::vsActive(), "plain iNES Vs. flag detected");
    check(nes::mapper == 99, "Vs. NROM runs as mapper 99");
    { H h; h.vs = false; check(load(h) && !nes::vsActive(), "non-Vs ROM clears Vs. mode"); }
    { H h; h.nes2 = true; h.ppu = 4; check(load(h) && nes::vsPpuType() == 4 && nes::vsDetectedPpuType() == 4, "NES 2.0 PPU type read"); }
    { H h; h.nes2 = true; h.ppu = 4; h.dev = 5; load(h); check(nes::vsSwapPads(), "NES 2.0 default device 5 = player 1 on $4017"); }
    { H h; h.nes2 = true; h.ppu = 4; h.dev = 4; load(h); check(!nes::vsSwapPads(), "NES 2.0 default device 4 = player 1 on $4016"); }
    { H h; h.nes2 = true; h.hw = 5; string e; check(!load(h, &e) && e.find("DualSystem") != string::npos, "DualSystem refused with a message"); }
    { H h; h.nes2 = true; h.hw = 5; h.vs = true; load(H());   // a refused file must not disturb the loaded game
      string e; load(h, &e); check(nes::vsActive() && nes::mapper == 99, "refused DualSystem leaves the current game alone"); }
    { nes::vsNameHint("Vs. Excitebike (Japan).nes"); H h; load(h); check(nes::vsPpuType() == 11, "file-name hint: Excitebike (Japan) -> RC2C05-04"); }
    { nes::vsNameHint("VS Duck Hunt (USA).nes"); H h; load(h); check(nes::vsPpuType() == 0, "file-name hint: Duck Hunt -> 2C03"); }
    { nes::vsNameHint("Vs. Castlevania.nes"); H h; load(h); check(nes::vsPpuType() == 3, "file-name hint: Castlevania -> 2C04-0002"); }
    { nes::vsNameHint("Vs. Dr. Mario.nes"); H h; load(h); check(nes::vsPpuType() == 4, "file-name hint: Dr. Mario -> 2C04-0003"); }
    { nes::vsNameHint("Vs. TKO Boxing.nes"); H h; load(h); check(nes::vsPpuType() == 4 && nes::vsHardware() == 2 && nes::vsInfo().find("protection") != string::npos, "file-name hint: TKO flags protection"); }
    { nes::vsNameHint("mystery.nes"); H h; load(h); check(nes::vsPpuType() == 0, "unknown name falls back to 2C03"); }
    nes::vsNameHint("");

    // ---- palettes ----
    { H h; h.nes2 = true; h.ppu = 0; load(h);
      check(nes::vsPcol(0) == 0xff6d6d6du, "2C03 colour $00 is 333");
      check(nes::vsPcol(0x30) == 0xffffffffu, "2C03 colour $30 is 777");
      check(nes::vsPcol(0x0d) == 0xff000000u, "2C03 colour $0D is black");
      check((nes::vsPcol(0 | 1 << 6) & 255) == 255, "red emphasis raises red to full");
      check((nes::vsPcol(0 | 4 << 6) >> 16 & 255) == 255, "blue emphasis raises blue to full"); }
    { H h; h.nes2 = true; h.ppu = 4; load(h); check(nes::vsPcol(0) == 0xffff00b6u, "2C04-0003 colour $00 is 507"); }
    { H h; h.nes2 = true; h.ppu = 2; load(h); check(nes::vsPcol(0) == 0xffb6b6ffu, "2C04-0001 colour $00 is 755"); }
    { H h; h.nes2 = true; h.ppu = 4; load(h); nes::vsSetPpuType(2); check(nes::vsPpuType() == 2, "palette type can be overridden"); nes::vsSetPpuType(-1); check(nes::vsPpuType() == 4, "and restored to the detected type"); }
    { H h; h.nes2 = true; h.ppu = 7; load(h); check(nes::vsPpuType() == 0, "an invalid PPU type falls back to 2C03"); }

    // ---- controller port bits ----
    { H h; load(h); nes::keys = 0; nes::keys2 = 0; nes::vsSetDip(0xa5); latchPads();
      check(rd(0x4016) == 0x08, "$4016: DIP 1 in bit 3, nothing else");
      latchPads(); check(rd(0x4017) == 0xa4, "$4017: DIP 3-8 in bits 2-7");
      nes::vsSetDip(0x02); latchPads(); check(rd(0x4016) == 0x10, "$4016: DIP 2 in bit 4");
      nes::vsSetDip(0); latchPads();
      nes::vsSetService(true); check((rd(0x4016) & 4) == 4, "service button is bit 2"); nes::vsSetService(false);
      latchPads(); nes::vsInsertCoin(0); check((rd(0x4016) & 0x60) == 0x20, "coin 1 is bit 5");
      latchPads(); nes::vsInsertCoin(1); nes::vsCoinT[0] = 0; check((rd(0x4016) & 0x60) == 0x40, "coin 2 is bit 6");
      nes::vsCoinT[1] = 0; nes::vsInsertCoin(0); nes::vsTick(); nes::vsTick(); latchPads(); check((rd(0x4016) & 0x20) != 0, "coin line still high after 2 frames");
      nes::vsTick(); latchPads(); check((rd(0x4016) & 0x20) == 0, "coin line released after 3 frames"); }
    { H h; load(h); nes::vsSetSwapStartSelect(true); nes::keys = 8; nes::keys2 = 0; latchPads();           // Start
      int a = rd(0x4016) & 1, b = rd(0x4016) & 1, c = rd(0x4016) & 1, d = rd(0x4016) & 1;
      check(a == 0 && b == 0 && c == 1 && d == 0, "Start is read as the Vs. button \"1\" (third bit)");
      nes::vsSetSwapStartSelect(false); latchPads(); a = rd(0x4016) & 1; b = rd(0x4016) & 1; c = rd(0x4016) & 1; d = rd(0x4016) & 1;
      check(a == 0 && b == 0 && c == 0 && d == 1, "with the swap off Start stays in the fourth bit");
      nes::vsSetSwapStartSelect(true); nes::keys = 0; }
    { H h; load(h); nes::vsSetSwapPads(false); nes::keys = 1; nes::keys2 = 0; latchPads();
      check((rd(0x4016) & 1) == 1 && (rd(0x4017) & 1) == 0, "player 1 on $4016");
      nes::vsSetSwapPads(true); latchPads(); check((rd(0x4016) & 1) == 0 && (rd(0x4017) & 1) == 1, "player 1 on $4017 when swapped");
      nes::keys = 0; nes::vsSetSwapPads(false); }
    { load(H()); H h; h.vs = false; load(h); nes::vsInsertCoin(0); check(nes::vsCoinT[0] == 0 && !nes::vsActive(), "coins do nothing on a normal NES game"); }

    // ---- RC2C05 quirks ----
    { H h; h.nes2 = true; h.ppu = 11; load(h); nes::runFrame(); nes::runFrame();
      W(0x2000, 0x18); check((nes::mask & 0x18) == 0x18, "RC2C05: $2000 acts as PPUMASK");
      W(0x2000, 0); W(0x2001, 0); check((nes::rd0(0x2002) & 0x1f) == 0x1b, "RC2C05-04 reads $1B in the low bits"); }
    { H h; h.nes2 = true; h.ppu = 10; load(h); check((nes::rd0(0x2002) & 0x1f) == 0x1c, "RC2C05-03 reads $1C"); }
    { H h; h.nes2 = true; h.ppu = 9; load(h); check((nes::rd0(0x2002) & 0x3f) == 0x3d, "RC2C05-02 reads $3D in bits 5-0"); }
    { H h; h.nes2 = true; h.ppu = 4; load(h); nes::runFrame(); nes::runFrame(); W(0x2001, 0x18); check((nes::mask & 0x18) == 0x18, "RP2C04: $2001 is still PPUMASK"); }

    // ---- 4 KB nametable RAM on every Vs. board, whatever the mapper ----
    for (int mp : {0, 1, 2, 4, 206, 99, 75}) {
        H h; h.mapper = mp; if (!load(h)) { check(false, "load mapper " + to_string(mp)); continue; }
        for (int i = 0; i < 4; i++) nes::ppuWr(0x2000 + i * 0x400 + 5, 10 + i);
        bool ok = true; for (int i = 0; i < 4; i++) ok = ok && nes::ppuRd(0x2000 + i * 0x400 + 5) == 10 + i;
        check(ok, "four distinct nametables, mapper " + to_string(mp));
        check(nes::ppuRd(0x3005) == 10, "$3000 mirrors $2000, mapper " + to_string(mp));
    }

    // ---- mapper 99: $4016 bit 2 selects the CHR bank ----
    { H h; h.chrKB = 16; load(h); nes::gNoLatch = true; check(nes::ppuRd(0) == 0, "CHR bank 0");
      W(0x4016, 4); check(nes::ppuRd(0) == 8, "$4016 bit 2 selects CHR bank 1"); W(0x4016, 0); check(nes::ppuRd(0) == 0, "and back"); nes::gNoLatch = false; }
    { H h; h.chrKB = 8; load(h); W(0x4016, 4); check(nes::ppuRd(0) == 0, "8 KB CHR ignores the bank bit"); }
    { H h; h.prgKB = 16; load(h); check(rd(0x8000) == rd(0xc000), "16 KB PRG is mirrored"); }
    { H h; load(h); check(rd(0xffff) == 3 && rd(0x8000) == 0, "32 KB PRG maps straight onto $8000-$FFFF"); }
    { H h; load(h); W(0x6000, 0x5a); check(rd(0x6000) == 0x5a, "work RAM at $6000"); }

    // ---- frames run, state round trip ----
    { H h; h.nes2 = true; h.ppu = 3; h.mapper = 4; load(h); nes::vsSetDip(0x5a);
      for (int f = 0; f < 4; f++) { nes::vsInsertCoin(f & 1); nes::runFrame(); }
      nes::ppuWr(0x2123, 0x77);
      auto st = nes::saveState(); nes::vsSetDip(0); nes::ppuWr(0x2123, 0); nes::vsSetPpuType(5);
      string err; check(nes::loadState(st.data(), st.size(), err), "state loads: " + err);
      check(nes::vsDip() == 0x5a && nes::vsPpuType() == 3 && nes::ppuRd(0x2123) == 0x77, "DIP, PPU type and nametable RAM restored");
      check(nes::vsPcol(0) == 0xff000000u, "palette rebuilt for the restored PPU type (2C04-0002 colour $00 is black)"); }
    for (int mp : {0, 1, 2, 4, 99}) { H h; h.mapper = mp; if (load(h)) { uint32_t g = 7; for (int f = 0; f < 20; f++) { g = g * 1664525u + 1013904223u; nes::keys = g >> 24; nes::vsSetService(g >> 20 & 1); nes::runFrame(); } } }

    // ---- real-world dumps: mapper 99 without the Vs. flag, underscore file names, and both PPU register orders ----
    auto loadCode = [&](const vector<uint8_t>& code, bool vsFlag) {
        vector<uint8_t> r(16, 0); r[0] = 'N'; r[1] = 'E'; r[2] = 'S'; r[3] = 26; r[4] = 2; r[5] = 1; r[6] = (99 & 15) << 4; r[7] = (99 & 0xf0) | (vsFlag ? 1 : 0);
        vector<uint8_t> prg(32768, 0xea); copy(code.begin(), code.end(), prg.begin()); prg[0x7ffc] = 0x00; prg[0x7ffd] = 0x80; prg[0x7ffa] = 0x00; prg[0x7ffb] = 0x80;
        r.insert(r.end(), prg.begin(), prg.end()); r.insert(r.end(), 8192, 0); string err; return nes::loadRom(r.data(), r.size(), err);
    };
    // SEI; LDA #$10; STA <ctrl>; wait vblank twice; LDA #$1E; STA <mask>; JMP *   (ctrl/mask are $2000/$2001 in the normal order, swapped on an RC2C05 board)
    auto prog = [&](int ctrl, int mask) { return vector<uint8_t>{0x78, 0xa9, 0x10, 0x8d, (uint8_t)ctrl, 0x20, 0xad, 0x02, 0x20, 0x10, 0xfb, 0xad, 0x02, 0x20, 0x10, 0xfb, 0xa9, 0x1e, 0x8d, (uint8_t)mask, 0x20, 0x4c, 0x15, 0x80}; };
    nes::vsNameHint("VS_Super_Mario_Bros__VS___a1_.nes");
    check(loadCode(prog(0x00, 0x01), false) && nes::vsActive(), "mapper 99 is a Vs. game even without the header flag");
    check(nes::vsPpuType() == 5 && !nes::vsRegisterSwap(), "normal-order code on a guessed RC2C05 game -> patched dump: RP2C04-0004, no swap");
    nes::runFrame(); nes::runFrame(); nes::runFrame(); check((nes::mask & 8) != 0, "normal-order dump boots and turns the background on");
    check(nes::vsInfo().find("RP2C04-0004 palette") != string::npos, "status text explains the palette choice");
    check(loadCode(prog(0x01, 0x00), true) && nes::vsActive(), "swapped-order code loads");
    check(nes::vsPpuType() == 11 && nes::vsRegisterSwap(), "swapped-order code -> original dump: stays RC2C05-04 with the swap on");
    nes::runFrame(); nes::runFrame(); nes::runFrame(); check((nes::mask & 8) != 0, "swapped-order dump boots and turns the background on");
    { H h; h.nes2 = true; h.ppu = 11; nes::vsNameHint(""); load(h); check(nes::vsRegisterSwap() && nes::vsPpuType() == 11, "a NES 2.0 RC2C05 header is trusted: swap on, no probing"); }
    { nes::vsNameHint("VS_Super_Mario_Bros__VS___a1_.nes"); H h; load(h); check(nes::vsPpuType() == 5 || nes::vsPpuType() == 11, "underscore file names are understood"); }
    { nes::vsNameHint("Vs. Excitebike.nes"); H h; load(h); check(nes::vsPpuType() == 4, "Excitebike (US) -> RP2C04-0003 (no RC2C05, so no probe)"); }
    nes::vsSetRegisterSwap(true); check(nes::vsRegisterSwap(), "register order can be set by hand"); nes::vsSetRegisterSwap(false);
    nes::vsNameHint("");
    printf("%d checks, %d failures\n", total, fails);
    return fails != 0;
}
