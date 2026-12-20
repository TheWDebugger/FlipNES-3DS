// nesanim_cli: command line converter for .nesanim files (portable; same code as the Windows dialog).
//   nesanim_cli in.gif -o out.nesanim [--nsf tune.nsf] [--song N] [--wav sound.wav] [--no-flac] [--pcm-rate HZ] [--normalize]
//               [--palette ID|auto] [--fit reject|fit|stretch|center] [--loop-mode 0|1|2] [--loops N|gif] [--region ntsc|pal]
//               [--title T] [--detect] [--list-palettes]
//   nesanim_cli --info file.nesanim
// Build: g++ -std=c++17 -O2 -w -Isrc tools/nesanim_cli.cpp src/nesanim_conv.cpp src/nes_core.cpp src/wav2studybox.cpp src/tapeprep.cpp -o nesanim_cli
#include "nesanim_conv.h"
#include "nes.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
static bool rd(const char* p, std::vector<uint8_t>& v) { std::ifstream f(p, std::ios::binary); if (!f) return false; v.assign(std::istreambuf_iterator<char>(f), {}); return true; }
int main(int argc, char** argv) {
    nes::init(); using namespace nanimconv; Options o; std::string in, out, nsf, wav; bool detect = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i]; auto val = [&]() -> const char* { if (i + 1 >= argc) { fprintf(stderr, "missing value for %s\n", a.c_str()); exit(2); } return argv[++i]; };
        if (a == "-o") out = val(); else if (a == "--nsf") nsf = val(); else if (a == "--song") o.nsfSong = atoi(val()); else if (a == "--wav") wav = val();
        else if (a == "--no-flac") o.flac = false; else if (a == "--pcm-rate") o.pcmRate = atoi(val()); else if (a == "--normalize") o.normalize = true;
        else if (a == "--palette") o.paletteId = val(); else if (a == "--title") o.title = val(); else if (a == "--detect") detect = true;
        else if (a == "--fit") { std::string v = val(); o.fit = v == "reject" ? FIT_REJECT : v == "stretch" ? FIT_STRETCH : v == "center" ? FIT_CENTER : FIT_FIT; }
        else if (a == "--loop-mode") o.loopMode = atoi(val()); else if (a == "--loops") { std::string v = val(); o.loopCount = v == "gif" ? -1 : atoi(v.c_str()); }
        else if (a == "--region") o.region = !strcmp(val(), "pal") ? 1 : 0; else if (a == "--no-key-palette") o.embedPalette = false;
        else if (a == "--list-palettes") { for (auto& c : standardCandidates()) printf("%-14s %s\n", c.id.c_str(), c.name.c_str()); return 0; }
        else if (a == "--dump-palette") { uint32_t p[64]; if (!nes::palPresetRGB(val(), 56, 72, p)) return 1; for (int i = 0; i < 64; i++) printf("%06X\n", p[i]); return 0; }
        else if (a == "--info") { std::vector<uint8_t> d; if (i + 1 >= argc || !rd(argv[++i], d)) { fprintf(stderr, "cannot read file\n"); return 1; } nanim::File f; std::string e; if (!nanim::parse(d.data(), d.size(), f, e)) { fprintf(stderr, "invalid: %s\n", e.c_str()); return 1; } fputs(nanim::describe(f).c_str(), stdout); return 0; }
        else if (a[0] == '-') { fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; } else in = a;
    }
    if (in.empty()) { fprintf(stderr, "usage: nesanim_cli in.gif -o out.nesanim [options]   (see the comment at the top of tools/nesanim_cli.cpp)\n"); return 2; }
    std::vector<uint8_t> gif; if (!rd(in.c_str(), gif)) { fprintf(stderr, "cannot read %s\n", in.c_str()); return 1; }
    if (detect) { Detection d; if (!detectPalette(gif, {}, d)) { fprintf(stderr, "%s\n", d.error.c_str()); return 1; } fputs(d.summary.c_str(), stdout); return 0; }
    if (out.empty()) { fprintf(stderr, "no output file (-o)\n"); return 2; }
    if (!nsf.empty() && !rd(nsf.c_str(), o.nsf)) { fprintf(stderr, "cannot read %s\n", nsf.c_str()); return 1; }
    if (!wav.empty() && !rd(wav.c_str(), o.wav)) { fprintf(stderr, "cannot read %s\n", wav.c_str()); return 1; }
    Result r; if (!convert(gif, o, r)) { fprintf(stderr, "error: %s\n", r.error.c_str()); return 1; }
    std::ofstream f(out, std::ios::binary); f.write((const char*)r.file.data(), r.file.size()); fputs(r.report.c_str(), stdout); return f ? 0 : 1;
}
