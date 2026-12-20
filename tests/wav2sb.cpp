// Command line wrapper around src/wav2studybox.cpp (the converter inside FlipNES.exe), for testing against tools/wav2studybox.py.
//   g++ -std=c++17 -O2 tests/wav2sb.cpp src/wav2studybox.cpp -o /tmp/wav2sb && /tmp/wav2sb in.wav out.studybox [--wav] [--data-channel N] [--leadin-bits N]
#include "../src/wav2studybox.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: wav2sb in.wav out.studybox [--wav] [--data-channel N] [--audio-channel N] [--leadin-bits N]\n"); return 2; }
    w2s::Options o; for (int i = 3; i < argc; i++) { if (!strcmp(argv[i], "--wav")) o.flac = false; else if (i + 1 < argc && !strcmp(argv[i], "--data-channel")) o.dataChannel = atoi(argv[++i]); else if (i + 1 < argc && !strcmp(argv[i], "--audio-channel")) o.audioChannel = atoi(argv[++i]); else if (i + 1 < argc && !strcmp(argv[i], "--leadin-bits")) o.leadinBits = atoi(argv[++i]); }
    FILE* f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; } std::vector<uint8_t> d; uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n); fclose(f);
    w2s::Result r; bool ok = w2s::convert(d, o, r); fputs(r.report.c_str(), stdout);
    if (!ok) { fprintf(stderr, "error: %s\n", r.error.c_str()); return 1; }
    f = fopen(argv[2], "wb"); fwrite(r.studybox.data(), 1, r.studybox.size(), f); fclose(f); printf("wrote %s (%zu bytes)\n", argv[2], r.studybox.size()); return 0;
}
