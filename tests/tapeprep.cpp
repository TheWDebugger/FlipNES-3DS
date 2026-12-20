// Command line wrapper around src/tapeprep.cpp (the WAV preparation inside FlipNES.exe), for tests.
//   g++ -std=c++17 -O2 tests/tapeprep.cpp src/tapeprep.cpp src/wav2studybox.cpp -o /tmp/tapeprep
//   /tmp/tapeprep in.wav out.wav [--mode auto|fix|make] [--channel N] [--no-level] [--once] [--gap S] [--pages N] [--page-file F]...
#include "../src/tapeprep.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
static bool slurp(const char* p, std::vector<uint8_t>& d) { FILE* f = fopen(p, "rb"); if (!f) { perror(p); return false; } uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n); fclose(f); return true; }
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: tapeprep in.wav out.wav [--mode auto|fix|make] [--channel N] [--no-level] [--once] [--gap S] [--pages N] [--page-file F]...\n"); return 2; }
    tp::Options o; for (int i = 3; i < argc; i++) { std::string a = argv[i]; bool more = i + 1 < argc;
        if (a == "--mode" && more) { std::string m = argv[++i]; o.mode = m == "fix" ? 1 : m == "make" ? 2 : 0; } else if (a == "--channel" && more) o.dataChannel = atoi(argv[++i]); else if (a == "--no-level") o.level = false;
        else if (a == "--once") o.narrationEach = false; else if (a == "--gap" && more) o.gap = atof(argv[++i]); else if (a == "--pages" && more) o.selfTestPages = atoi(argv[++i]);
        else if (a == "--page-file" && more) { std::vector<uint8_t> d; if (!slurp(argv[++i], d)) return 1; o.pageFiles.push_back(d); } }
    std::vector<uint8_t> in; if (!slurp(argv[1], in)) return 1; tp::Result r; bool ok = tp::prepare(in, o, r); fputs(r.report.c_str(), stdout);
    if (!ok) { fprintf(stderr, "error: %s\n", r.error.c_str()); return 1; }
    FILE* f = fopen(argv[2], "wb"); fwrite(r.wav.data(), 1, r.wav.size(), f); fclose(f); printf("wrote %s (%zu bytes)\n", argv[2], r.wav.size()); return 0;
}
