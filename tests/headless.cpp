// Headless runner: mirrors ref/run_ref.js so traces can be diffed.
// usage: headless rom frames out_prefix [ntsc|pal] [flags]
#include "../src/nes.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
using namespace std;
static vector<float> audio;
static void sink(const float* a, int n) { if (n < 0) return; for (int i = 0; i < n; i++) audio.push_back(a[i]); }
static uint32_t crc(const uint8_t* d, size_t n) { uint32_t c = 0xFFFFFFFFu; for (size_t i = 0; i < n; i++) { c ^= d[i]; for (int j = 0; j < 8; j++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); } return ~c; }
int main(int argc, char** argv) {
    if (argc < 4) return 1;
    FILE* f = fopen(argv[1], "rb"); if (!f) return 2; vector<uint8_t> rom; { uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) rom.insert(rom.end(), b, b + n); } fclose(f);
    int frames = atoi(argv[2]); string out = argv[3]; string region = argc > 4 ? argv[4] : "ntsc", extra = argc > 5 ? argv[5] : "";
    nes::hooks.audio = sink; nes::init(); nes::cps = 40.58;
    auto has = [&](const char* s) { return extra.find(s) != string::npos; };
    if (region == "pal") nes::setRegion(1);
    if (has("bypass")) { nes::bySpr = 1; nes::byL8 = 1; }
    if (has("epsm1")) { nes::epMode = 1; }
    if (has("crush")) nes::crushOn = true;
    string err; if (!nes::loadRom(rom.data(), rom.size(), err)) { fprintf(stderr, "load: %s\n", err.c_str()); return 3; }
    if (region == "pal") nes::setRegion(1);
    FILE* tr = fopen((out + ".trace").c_str(), "w"); size_t aPos = 0;
    for (int fr = 0; fr < frames; fr++) {
        uint32_t kk = (uint32_t)(((uint64_t)fr * 2654435761ull >> 7) & 255);   // JS: ((f*2654435761)>>>7)&255 on doubles
        double prod = (double)fr * 2654435761.0; uint32_t u = (uint32_t)(uint64_t)prod; kk = (u >> 7) & 255;
        nes::keys = (fr % 5 == 4) ? 0 : (int)kk; nes::keys2 = (int)((kk * 7 + fr) & 255);
        if (has("soft") && fr == 20) nes::softReset();
        if (has("hard") && fr == 25) nes::hardReset();
        nes::runFrame();
        auto r = nes::cpuRegs();
        // fb crc over RGBA bytes (same memory layout as the JS Uint32Array)
        uint32_t fbc = crc((const uint8_t*)nes::fb, sizeof nes::fb);
        vector<uint8_t> mem; mem.insert(mem.end(), nes::ram, nes::ram + 2048); mem.insert(mem.end(), nes::pram, nes::pram + 32); mem.insert(mem.end(), nes::oam, nes::oam + 256); mem.insert(mem.end(), nes::vram, nes::vram + 2048);
        uint32_t mc = crc(mem.data(), mem.size()), sr = crc(nes::sram.data(), nes::sram.size());
        size_t na = audio.size() - aPos; aPos = audio.size();
        extern int dbgVbl(), dbgS0(), dbgOvf(), dbgIrq(), dbgNmi(), dbgW(), dbgOa();
        fprintf(tr, "%d %d %d %d %d %d %d %lld %d %d %d %d %d %d %d %d %d %d %d %x %x %x %zu\n", fr, r.A, r.X, r.Y, r.sp, r.pc, r.p, (long long)r.cyc, r.ctrl, r.mask, r.v, r.t, dbgW(), dbgOa(), dbgVbl(), dbgS0(), dbgOvf(), dbgIrq(), dbgNmi(), fbc, mc, sr, na);
    }
    fclose(tr);
    FILE* fa = fopen((out + ".audio").c_str(), "wb"); fwrite(audio.data(), 4, audio.size(), fa); fclose(fa);
    printf("cpp done %d frames, %zu samples\n", frames, audio.size());
    return 0;
}
