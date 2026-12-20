#include "../src/nes.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
using namespace std;
static vector<float> aud; static void sink(const float* a, int n) { if (n > 0) aud.insert(aud.end(), a, a + n); }
static uint32_t h(const void* d, size_t n) { uint32_t x = 2166136261u; const uint8_t* p = (const uint8_t*)d; for (size_t i = 0; i < n; i++) { x ^= p[i]; x *= 16777619u; } return x; }
int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb"); vector<uint8_t> rom; uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) rom.insert(rom.end(), b, b + n); fclose(f);
    nes::hooks.audio = sink; nes::init(); nes::cps = 40.58; string err; if (!nes::loadRom(rom.data(), rom.size(), err)) { puts(err.c_str()); return 2; }
    for (int i = 0; i < 40; i++) { nes::keys = i * 37 & 255; nes::runFrame(); }
    auto st = nes::saveState();
    auto run = [&]() { aud.clear(); uint32_t acc = 0; for (int i = 0; i < 50; i++) { nes::keys = (i * 91 + 5) & 255; nes::runFrame(); acc = acc * 31 + h(nes::fb, sizeof nes::fb); } return make_pair(acc, h(aud.data(), aud.size() * 4)); };
    auto a = run();
    if (!nes::loadState(st.data(), st.size(), err)) { printf("load failed: %s\n", err.c_str()); return 3; }
    auto c = run();
    printf("%s video %s audio %s\n", argv[1], a.first == c.first ? "OK" : "MISMATCH", a.second == c.second ? "OK" : "MISMATCH");
    return !(a == c);
}
