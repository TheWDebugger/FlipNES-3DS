#include "../src/nes.h"
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>
using namespace std;
static vector<float> aud; static void sink(const float* a, int n) { if (n > 0) aud.insert(aud.end(), a, a + n); }
static vector<uint8_t> slurp(const char* p) { FILE* f = fopen(p, "rb"); vector<uint8_t> r; if (!f) return r; uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) r.insert(r.end(), b, b + n); fclose(f); return r; }
int main(int argc, char** argv) {
    int fails = 0; auto check = [&](bool ok, const char* what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; };
    nes::hooks.audio = sink; nes::init(); nes::cps = 40.58; string err;
    auto rom = slurp(argv[1]);
    // 1. bitcrush really changes the output (fewer distinct sample values)
    nes::loadRom(rom.data(), rom.size(), err); for (int i = 0; i < 40; i++) nes::runFrame(); set<float> a(aud.begin(), aud.end()); aud.clear();
    nes::crushOn = true; nes::hardReset(); for (int i = 0; i < 40; i++) nes::runFrame(); set<float> b(aud.begin(), aud.end()); nes::crushOn = false; aud.clear();
    printf("distinct sample values: normal %zu, crushed %zu\n", a.size(), b.size()); check(b.size() < a.size() / 2 && !b.empty(), "bitcrush quantizes the audio");
    // 2. movie playback (FM2 text)
    string fm2 = "version 3\nemuVersion 22020\nromFilename test\npalFlag 0\nport0 1\nport1 0\nport2 0\n"; for (int i = 0; i < 30; i++) fm2 += (i == 5 ? "|1|........|........||\n" : i % 2 ? "|0|R.....BA|........||\n" : "|0|..D.T...|........||\n");
    nes::Movie m; check(nes::movieParseText(fm2, "FM2", m, err) && m.n == 30 && m.p1[1] == (128 | 2 | 1), "FM2 text parses (R+B+A = 0x83)"); check(m.cmd[5] == 1, "soft reset command parsed");
    nes::loadRom(rom.data(), rom.size(), err); check(nes::movieStart(m, err), "movie starts"); int f = 0; while (nes::movieActive() && f < 100) { nes::runFrame(); f++; } printf("  movie ended after %d frames (offset %.1f)\n", f, nes::tasOffset); check(!nes::movieActive() && f >= 26 && f <= 36, "movie plays to the end and hands control back");
    // 3. BK2 parsing
    nes::Movie k; string log = "[Input]\nLogKey:#Reset|Power|P1 Up|P1 Down|P1 Left|P1 Right|P1 Start|P1 Select|P1 B|P1 A|\n|.|.|U...|....|\n"; log = "[Input]\nLogKey:#Reset|Power|P1 Up|P1 Down|P1 Left|P1 Right|P1 Start|P1 Select|P1 B|P1 A|\n|.|.|U.......|\n"; log = "[Input]\nLogKey:#Reset|Power|P1 Up|P1 Down|P1 Left|P1 Right|P1 Start|P1 Select|P1 B|P1 A|\n|.|.|U|.|.|.|.|.|.|.|\n";
    bool okbk = nes::movieParseBK2("LogKey:#Reset|Power|P1 Up|P1 Down|P1 Left|P1 Right|P1 Start|P1 Select|P1 B|P1 A|\n|.|.|U.......|\n|.|.|........|\n", "Platform NES\nGameName test\n", k, err); if (!okbk) printf("  bk2: %s\n", err.c_str()); check(okbk && k.n == 2 && k.p1[0] == 16, "BK2 input log parses");
    // 4. cheats
    nes::Cheat c; check(nes::cheatParse("SXIOPO infinite", c, err) && c.a == 0x91D9 && c.v == 0xAD, "Game Genie SXIOPO decodes to $91D9 = AD"); check(nes::cheatParse("075A:09 lives", c, err) && c.a == 0x75A && c.v == 9 && c.name == "lives", "hex cheat parses"); check(!nes::cheatParse("075A", c, err), "bad cheat is rejected");
    // 5. FDS with a synthetic BIOS and disk
    vector<uint8_t> bios(8192, 0xEA); bios[0x1ffc] = 0x00; bios[0x1ffd] = 0xE0; bios[0x1ffa] = 0x00; bios[0x1ffb] = 0xE0; bios[0x1ffe] = 0x00; bios[0x1fff] = 0xE0; bios[0] = 0x4C; bios[1] = 0x00; bios[2] = 0xE0;   // JMP $E000 forever
    check(nes::isFdsBios(bios.data(), bios.size()), "synthetic BIOS is recognised"); string info; nes::fdsSetBios(bios.data(), bios.size(), true, info); check(nes::fdsHasBios(), "BIOS accepted");
    vector<uint8_t> disk(65500 * 2, 0); const char* h = "*NINTENDO-HVC*"; for (int s = 0; s < 2; s++) { disk[s * 65500] = 1; memcpy(&disk[s * 65500 + 1], h, 14); disk[s * 65500 + 0x16] = (uint8_t)s; }
    check(nes::isFdsDisk(disk.data(), disk.size()), "synthetic disk is recognised"); check(nes::loadRom(disk.data(), disk.size(), err), "FDS disk loads"); check(nes::fdsSideCount() == 2 && nes::fdsIsActive(), "two sides seen");
    for (int i = 0; i < 60; i++) { nes::keys = i & 255; nes::runFrame(); }
    nes::fdsChangeSide(-1); for (int i = 0; i < 5; i++) nes::runFrame(); check(!nes::fdsInserted(), "eject works"); nes::fdsInsertNow(1); for (int i = 0; i < 20; i++) nes::runFrame(); check(nes::fdsInserted() && nes::fdsCurrentSide() == 1, "insert side B works");
    auto st = nes::saveState(); for (int i = 0; i < 10; i++) nes::runFrame(); check(nes::loadState(st.data(), st.size(), err), "FDS state round trip loads");
    bool lost; auto out = nes::fdsSaveDisk(lost); check(out.size() == 16 + 65500 * 2 && out[0] == 'F' && out[4] == 2, "disk image export has an FDS header");
    // 6. state refuses another game
    nes::loadRom(rom.data(), rom.size(), err); nes::runFrame(); string bad; check(!nes::loadState(st.data(), st.size(), bad), "a state from another game is refused");
    printf("%d failure(s)\n", fails); return fails;
}
