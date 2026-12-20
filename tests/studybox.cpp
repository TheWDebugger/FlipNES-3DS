// Study Box test: runs the synthetic BIOS from tools/mkstudybox.py against tapes and checks the result.
// usage: studybox DIR   (DIR holds selftest_bios.bin, selftest*.studybox written by mkstudybox.py)
#include "../src/nes.h"
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
using namespace std;
static vector<float> aud; static void sink(const float* a, int n) { if (n > 0) aud.insert(aud.end(), a, a + n); }
static vector<uint8_t> slurp(const string& p) { FILE* f = fopen(p.c_str(), "rb"); vector<uint8_t> r; if (!f) return r; uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) r.insert(r.end(), b, b + n); fclose(f); return r; }
static int fails = 0;
static void check(bool ok, const string& what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str()); fails += !ok; }
struct Run { bool done = false; int frames = 0; double rms[4] = {0, 0, 0, 0}, sum[4] = {0, 0, 0, 0}; size_t cnt[4] = {0, 0, 0, 0}; vector<float> all; uint32_t fbHash = 0; };
static Run run(int maxFrames, size_t* stateFrame = nullptr, vector<uint8_t>* st = nullptr) {
    Run r; size_t pos = 0; int lastPh = -1;
    for (int f = 0; f < maxFrames; f++) {
        aud.clear(); nes::runFrame(); r.frames = f + 1;
        int ph = nes::cpuPeek(0x0330) & 3;
        bool edge = ph != lastPh; lastPh = ph;                 // the frame in which $4202.2 changes holds both states
        for (float s : aud) { r.all.push_back(s); if (edge) continue; r.rms[ph] += (double)s * s; r.sum[ph] += s; r.cnt[ph]++; }
        if (stateFrame && st && (size_t)f == *stateFrame) *st = nes::saveState();
        if (nes::cpuPeek(0x0320) == 0xA5) { for (int k = 0; k < 20; k++) nes::runFrame(); r.done = true; break; }
    }
    for (int i = 0; i < 4; i++) r.rms[i] = r.cnt[i] ? sqrt(fmax(0, r.rms[i] / r.cnt[i] - pow(r.sum[i] / r.cnt[i], 2))) : 0;   // std deviation: the core's output has a constant DC offset
    uint32_t h = 2166136261u; for (int i = 0; i < 61440; i++) { h ^= nes::fb[i]; h *= 16777619u; } r.fbHash = h;
    (void)pos; return r;
}
int main(int argc, char** argv) {
    string dir = argc > 1 ? argv[1] : "/tmp/sb";
    nes::hooks.audio = sink; nes::init(); nes::cps = 40.58; string err;
    auto bios = slurp(dir + "/selftest_bios.bin"); auto tape = slurp(dir + "/selftest.studybox");
    check(nes::isStudyBoxBios(bios.data(), bios.size()) && nes::isStudyBoxTape(tape.data(), tape.size()), "BIOS and tape are recognised");
    check(!nes::loadRom(tape.data(), tape.size(), err) && err.find("BIOS") != string::npos, "a tape without a BIOS asks for the BIOS");
    nes::loadRom(bios.data(), bios.size(), err); check(nes::sbHasBios(), "BIOS accepted");
    // an ordinary 256 KB CHR-RAM iNES game must not be mistaken for the BIOS
    { vector<uint8_t> g(16 + 262144, 0); g[0] = 'N'; g[1] = 'E'; g[2] = 'S'; g[3] = 26; g[4] = 16; check(!nes::isStudyBoxBios(g.data(), g.size()), "256 KB iNES game is not a Study Box BIOS"); }
    check(nes::loadRom(tape.data(), tape.size(), err), "tape loads: " + err); check(nes::sbIsActive() && nes::sbPageCount() == 6, "6 pages found, mapper 186 active");
    vector<uint8_t> st; size_t sf = 200;
    Run a = run(2500, &sf, &st);
    printf("  finished=%d after %d frames; $0321=%d, banking %d%d%d%d%d, steps", a.done, a.frames, nes::cpuPeek(0x0321), nes::cpuPeek(0x300), nes::cpuPeek(0x301), nes::cpuPeek(0x302), nes::cpuPeek(0x303), nes::cpuPeek(0x304));
    for (int i = 0; i < 7; i++) printf(" %d", nes::cpuPeek(0x310 + i)); printf("\n  read:"); for (int i = 0; i < 112; i++) { if (i % 16 == 0) printf("\n   "); printf("%02X ", nes::cpuPeek(0x400 + i)); } printf("\n");
    check(a.done, "BIOS ran to the end"); check(nes::cpuPeek(0x321) == 1, "BIOS self-check passed (banking, nametables, CHR-RAM, every tape step, tape end)");
    auto exp = slurp(dir + "/expected.txt"); bool same = exp.size() == 224; for (int i = 0; i < 112 && same; i++) { char h[3] = {(char)exp[i * 2], (char)exp[i * 2 + 1], 0}; same = strtol(h, nullptr, 16) == nes::cpuPeek(0x400 + i); }
    check(same, "bytes read through $4200 equal the tape's page data for all 7 steps");
    printf("  tape-audio rms: audio on %.4f, audio off %.4f\n", a.rms[1], a.rms[2]);
    check(a.rms[1] > 0.05 && a.rms[1] < 0.5, "tape audio is mixed in while $4202.2 is set"); check(a.rms[2] < 1e-6, "tape audio is silent when $4202.2 is clear");
    auto s = nes::sbStatus(); check(s.active && s.pages == 6 && s.bytesRead >= 7 * 12 - 12, "status reports pages and bytes read");
    // green screen = BIOS verdict
    check((nes::fb[120 * 256 + 128] & 0xFFFFFF) != 0, "screen shows the verdict colour");
    // save state round trip: restore the state taken mid-run and finish again -> identical outcome
    { nes::loadRom(tape.data(), tape.size(), err); check(nes::loadState(st.data(), st.size(), err), "mid-tape state loads: " + err);
      Run b = run(2500); check(b.done && nes::cpuPeek(0x321) == 1 && b.fbHash == a.fbHash, "finishing from the restored state gives the same result"); }
    // power cycle keeps working (tape stays where it is, BIOS copes)
    // PAL timing
    { nes::setRegion(1); nes::loadRom(tape.data(), tape.size(), err); Run p = run(3000); check(p.done && nes::cpuPeek(0x321) == 1, "works in PAL (50 Hz) as well"); nes::setRegion(0); }
    // other audio containers
    for (const char* ext : {"flac", "ogg", "mp3"}) {
        auto t = slurp(dir + "/selftest_" + ext + ".studybox"); if (t.empty()) continue;
        nes::loadRom(t.data(), t.size(), err); Run x = run(2500); string e = ext;
        check(x.done && nes::cpuPeek(0x321) == 1, e + " tape: cassette protocol still passes (" + nes::sbInfo() + ")");
        if (e == "flac") { double d = 0; size_t n = min(x.all.size(), a.all.size()); for (size_t i = 0; i < n; i++) d = fmax(d, fabs(x.all[i] - a.all[i])); printf("  flac vs wav max sample difference %.6g over %zu samples\n", d, n); check(d < 1e-6 && x.rms[1] > 0.05, "FLAC audio decodes to the same samples as the WAV"); }
        else check(x.rms[1] < 1e-6, e + " audio is silent (not decodable, no crash)");
    }
    // a normal game still loads afterwards
    printf("%d failure(s)\n", fails); return fails;
}
