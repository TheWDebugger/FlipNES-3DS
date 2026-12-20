// Headless .nesanim player for the tests.
//   anim play FILE FRAMES [--audio out.f32] [--dump DIR EVERY] [--state]
// Runs FRAMES emulated frames, prints "frame i: shown=N" lines, writes the mono audio (float32) and the framebuffer every EVERY frames
// as RGB files (DIR/fNNNN.rgb), and with --state checks a save-state round trip and a reload.
#include "nes.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
static std::vector<float> aud;
static void onAudio(const float* s, int n) { if (n > 0) aud.insert(aud.end(), s, s + n); }
static void onMsg(const char* m) { fprintf(stderr, "msg: %s\n", m); }
int main(int argc, char** argv) {
    if (argc < 4 || strcmp(argv[1], "play")) { fprintf(stderr, "usage: anim play FILE FRAMES [--audio f] [--dump DIR EVERY] [--state]\n"); return 2; }
    std::ifstream f(argv[2], std::ios::binary); std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {}); int frames = atoi(argv[3]);
    const char *audOut = nullptr, *dir = nullptr, *then = nullptr; int every = 0; bool state = false; std::vector<int> peeks; bool quiet = false;
    for (int i = 4; i < argc; i++) { if (!strcmp(argv[i], "--audio")) audOut = argv[++i]; else if (!strcmp(argv[i], "--dump")) { dir = argv[++i]; every = atoi(argv[++i]); } else if (!strcmp(argv[i], "--state")) state = true; else if (!strcmp(argv[i], "--quiet")) quiet = true; else if (!strcmp(argv[i], "--then")) then = argv[++i]; else if (!strcmp(argv[i], "--peek")) { for (char* t = strtok(argv[++i], ","); t; t = strtok(nullptr, ",")) peeks.push_back((int)strtol(t, nullptr, 0)); } }
    nes::hooks.audio = onAudio; nes::hooks.msg = onMsg; nes::init(); nes::setOutputRate(44100);
    std::string err; if (!nes::loadRom(d.data(), d.size(), err)) { fprintf(stderr, "load failed: %s\n", err.c_str()); return 1; }
    printf("active=%d region=%d\n", (int)nes::animIsActive(), nes::reg);
    std::vector<uint8_t> st; int shownAt = -1;
    for (int i = 0; i < frames; i++) {
        nes::runFrame(); auto s = nes::animStatus(); if (!quiet) printf("frame %d: shown=%d t=%.3f loops=%d\n", i, s.frame, s.seconds, s.loopsDone);
        if (dir && every && i % every == 0) { char p[512]; snprintf(p, sizeof p, "%s/f%04d.rgb", dir, i); std::ofstream o(p, std::ios::binary); for (int k = 0; k < 61440; k++) { uint32_t c = nes::fb[k]; char b[3] = {(char)(c & 255), (char)(c >> 8 & 255), (char)(c >> 16 & 255)}; o.write(b, 3); } }
        if (state && i == frames / 2) { st = nes::saveState(); shownAt = i; }
    }
    if (state && !st.empty()) {
        std::string e; if (!nes::loadState(st.data(), st.size(), e)) { printf("STATE LOAD FAILED: %s\n", e.c_str()); return 1; }
        nes::runFrame(); auto s = nes::animStatus(); printf("after state load (saved at %d): shown=%d t=%.3f\n", shownAt, s.frame, s.seconds);
    }
    for (int a : peeks) printf("ram[%02x]=%d\n", a, nes::ram[a]);
    if (then) {
        std::ifstream g(then, std::ios::binary); std::vector<uint8_t> r((std::istreambuf_iterator<char>(g)), {}); std::string e2;
        if (!nes::loadRom(r.data(), r.size(), e2)) { printf("then: load failed: %s\n", e2.c_str()); } else { for (int i = 0; i < 3; i++) nes::runFrame(); printf("then: active=%d mapper=%d\n", (int)nes::animIsActive(), nes::mapper); }
    }
    if (audOut) { std::ofstream o(audOut, std::ios::binary); o.write((const char*)aud.data(), aud.size() * 4); }
    return 0;
}
