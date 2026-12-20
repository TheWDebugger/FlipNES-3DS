#include "../src/win/util.h"
#include <cstdio>
#include <fstream>
#include <iterator>
static std::vector<uint8_t> slurp(const char* p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), {}); }
int main(int argc, char** argv) {
    auto z = slurp(argv[1]); std::vector<ZipEntry> es; if (!zipList(z, es)) { puts("zipList failed"); return 1; }
    int bad = 0; for (auto& e : es) { std::vector<uint8_t> d; bool ok = zipRead(z, e, d); auto ref = slurp((std::string(argv[2]) + "/" + e.name).c_str()); bool same = ok && d == ref; printf("%s method=%d %s\n", e.name.c_str(), e.method, same ? "OK" : "BAD"); bad += !same; }
    // PNG + GIF from a synthetic image
    int w = 64, h = 48; std::vector<uint32_t> px(w * h); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) px[y * w + x] = 0xFF000000u | (x * 4) | (y * 5) << 8 | ((x ^ y) * 3) << 16;
    auto png = pngEncode(px.data(), w, h); FILE* f = fopen("/tmp/u.png", "wb"); fwrite(png.data(), 1, png.size(), f); fclose(f);
    GifWriter g; g.begin(w, h); g.frame(px.data(), 3); std::vector<uint32_t> p2(px); for (auto& c : p2) c ^= 0x00FFFFFF; g.frame(p2.data(), 3);
    std::vector<uint32_t> few(w * h); for (int i = 0; i < w * h; i++) few[i] = 0xFF000000u | ((i / 7) % 5) * 50; g.frame(few.data(), 3);   // < 256 colours path
    auto gif = g.finish(); f = fopen("/tmp/u.gif", "wb"); fwrite(gif.data(), 1, gif.size(), f); fclose(f);
    return bad;
}
