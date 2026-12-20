// Capture-card / NTSC filter tests. video.cpp has no Windows dependencies, so it is compiled straight in.
// build: g++ -O2 -std=c++17 -fsanitize=address,undefined -I../src/win capture.cpp -o capture && ./capture
#include "../src/win/video.cpp"
#include <chrono>
#include <cstdio>
static int fails = 0, total = 0;
static void check(bool ok, const char* what) { total++; if (!ok) { fails++; printf("FAIL %s\n", what); } }
static uint32_t ABGR(int r, int g, int b) { return 0xff000000u | (uint32_t)b << 16 | (uint32_t)g << 8 | r; }
static int R(uint32_t p) { return p >> 16 & 255; } static int G(uint32_t p) { return p >> 8 & 255; } static int B(uint32_t p) { return p & 255; }
struct Scene {
    std::vector<uint32_t> fb = std::vector<uint32_t>(61440); std::vector<uint16_t> idx = std::vector<uint16_t>(61440);
    void fill(int index, uint32_t rgb) { std::fill(fb.begin(), fb.end(), rgb); std::fill(idx.begin(), idx.end(), (uint16_t)index); }
    void set(int x, int y, int index, uint32_t rgb) { fb[y * 256 + x] = rgb; idx[y * 256 + x] = (uint16_t)index; }
};
static VideoFrame render(const Scene& s, const char* id, int parity = 0, uint32_t backdrop = 0, int backdropIdx = 0x0f) {
    VideoExtra ex; ex.pxi = s.idx.data(); ex.backdrop = backdrop; ex.backdropIdx = backdropIdx; ex.parity = parity;
    VideoFrame v; videoRender(s.fb.data(), filterIndex(id), 0, 0, 0, 0, v, &ex); return v;
}
int main() {
    const uint32_t SKY = ABGR(151, 152, 255), WHITE = ABGR(255, 255, 255), BLACK = ABGR(0, 0, 0), BRICK = ABGR(123, 80, 0);
    // --- the filters exist, other filters are unaffected
    check(videoIsCapture(filterIndex("capture")) && videoIsCapture(filterIndex("captureRF")) && !videoIsCapture(filterIndex("none")), "capture filters are flagged");
    { Scene s; s.fill(0x22, SKY); VideoFrame v; videoRender(s.fb.data(), filterIndex("none"), 0, 0, 0, 0, v); check(v.w == 256 && v.h == 240 && v.aspect == 0, "ordinary filters keep their size and no aspect override"); }
    // --- frame geometry and bars
    for (const char* id : {"capture", "captureRF"}) {
        Scene s; s.fill(0x22, SKY); VideoFrame v = render(s, id, 0, SKY, 0x22);
        check(v.w == 852 && v.h == 480 && v.bgra.size() == 852u * 480, id);
        check(std::abs(v.aspect - 852.0 / 480) < 1e-9, "frame carries its own aspect (4:3 picture + bars = 71:40)");
        bool bars = true; for (int y = 0; y < 480; y++) for (int x = 0; x < 852; x++) if ((x < 106 || x >= 746) && v.bgra[(size_t)y * 852 + x] != 0xFF000000u) bars = false;
        check(bars, "side bars are exactly black, 106 px each");
        uint32_t c = v.bgra[(size_t)240 * 852 + 430]; check(std::abs(R(c) - 151) <= 8 && std::abs(G(c) - 152) <= 8 && std::abs(B(c) - 255) <= 4, "flat sky stays sky");
        check(v.bgra[(size_t)240 * 852 + 110] != 0xFF000000u && v.bgra[(size_t)240 * 852 + 740] != 0xFF000000u, "picture area reaches both edges of the 640 px window (the border shows the backdrop)");
        check(v.bgra[(size_t)479 * 852 + 430] == 0xFF000000u, "bottom rows below the NES picture are black");
    }
    // --- horizontal position: a one-pixel white column at NES x = 128 on black
    { Scene s; s.fill(0x0f, BLACK); for (int y = 0; y < 240; y++) s.set(128, y, 0x30, WHITE);
      VideoFrame v = render(s, "capture", 0, BLACK, 0x0f); int best = 0, bx = 0; for (int x = 106; x < 746; x++) { int g = G(v.bgra[(size_t)200 * 852 + x]); if (g > best) { best = g; bx = x; } }
      double want = 136.82 + 128.5 * 590.0 / 256; check(std::abs(bx - want) <= 1.5, "NES pixel 128 lands where the capture put it"); }
    // --- line doubling: a one-line white row on black fills two output rows
    { Scene s; s.fill(0x0f, BLACK); for (int x = 0; x < 256; x++) s.set(x, 100, 0x30, WHITE);
      VideoFrame v = render(s, "capture", 0, BLACK, 0x0f); int rows = 0, first = -1; for (int y = 0; y < 480; y++) if (G(v.bgra[(size_t)y * 852 + 430]) > 100) { rows++; if (first < 0) first = y; }
      check(rows >= 2 && rows <= 4 && first >= 194 && first <= 196, "each NES line becomes two rows (line 100 -> rows 195-196)"); }
    // --- NTSC composite: flat colours decode to the palette they stand for
    struct Flat { int idx; uint32_t rgb; int tol; };
    for (Flat f : {Flat{0x22, SKY, 14}, Flat{0x17, BRICK, 22}, Flat{0x30, WHITE, 8}, Flat{0x0f, BLACK, 6}}) {
        Scene s; s.fill(f.idx, f.rgb); VideoFrame v = render(s, "captureRF", 0, f.rgb, f.idx); uint32_t c = v.bgra[(size_t)240 * 852 + 430];
        int d = std::abs(R(c) - (int)(f.rgb & 255)) + std::abs(G(c) - (int)(f.rgb >> 8 & 255)) + std::abs(B(c) - (int)(f.rgb >> 16 & 255));
        char n[64]; snprintf(n, 64, "NTSC decode of palette index $%02X within %d of its colour (got %d,%d,%d)", f.idx, f.tol * 3, R(c), G(c), B(c)); check(d <= f.tol * 3, n);
    }
    // --- artifacts: 1-pixel black/white stripes turn coloured through the composite stage, but stay grey in the plain capture filter
    { Scene s; s.fill(0x0f, BLACK); for (int y = 0; y < 240; y++) for (int x = 0; x < 256; x++) if (x & 1) s.set(x, y, 0x30, WHITE);
      int chromaRF = 0, chromaPlain = 0; VideoFrame a = render(s, "captureRF"), b = render(s, "capture");
      for (int x = 200; x < 600; x++) { uint32_t p = a.bgra[(size_t)200 * 852 + x], q = b.bgra[(size_t)200 * 852 + x]; chromaRF = std::max(chromaRF, std::max({R(p), G(p), B(p)}) - std::min({R(p), G(p), B(p)})); chromaPlain = std::max(chromaPlain, std::max({R(q), G(q), B(q)}) - std::min({R(q), G(q), B(q)})); }
      check(chromaRF > 12, "NTSC stage makes colour out of fine luma detail (artifact colours)"); check(chromaPlain <= 4, "the plain capture filter stays grey on the same pattern"); }
    // --- dot crawl: the phase moves with the line and with the frame parity; the same input is deterministic
    { Scene s; s.fill(0x0f, BLACK); for (int y = 0; y < 240; y++) for (int x = 0; x < 256; x++) if (x & 1) s.set(x, y, 0x30, WHITE);
      VideoFrame p0 = render(s, "captureRF", 0), p0b = render(s, "captureRF", 0), p1 = render(s, "captureRF", 1);
      check(p0.bgra == p0b.bgra, "deterministic for the same frame"); check(p0.bgra != p1.bgra, "frame parity changes the artifact pattern (dot crawl)");
      bool linesDiffer = false; for (int x = 200; x < 600; x++) if (p0.bgra[(size_t)200 * 852 + x] != p0.bgra[(size_t)202 * 852 + x]) linesDiffer = true; check(linesDiffer, "neighbouring scanlines have different colour phase"); }
    // --- RGB-driven composite (Vs. System and other RGB PPUs: no palette indices): colours come out as they went in, and fine detail still turns into artifacts
    { for (uint32_t col : {SKY, BRICK, ABGR(0, 127, 0), ABGR(200, 40, 220)}) {
          Scene s; s.fill(0, col); VideoExtra ex; ex.pxi = nullptr; ex.backdrop = col; VideoFrame v; videoRender(s.fb.data(), filterIndex("captureRF"), 0, 0, 0, 0, v, &ex);
          uint32_t c = v.bgra[(size_t)240 * 852 + 430]; int d = std::abs(R(c) - (int)(col & 255)) + std::abs(G(c) - (int)(col >> 8 & 255)) + std::abs(B(c) - (int)(col >> 16 & 255));
          char n[96]; snprintf(n, 96, "RGB composite keeps flat colour (%d,%d,%d) -> (%d,%d,%d)", (int)(col & 255), (int)(col >> 8 & 255), (int)(col >> 16 & 255), R(c), G(c), B(c)); check(d <= 9, n); }
      Scene s; s.fill(0x0f, BLACK); for (int y = 0; y < 240; y++) for (int x = 0; x < 256; x++) if (x & 1) s.set(x, y, 0x30, WHITE);
      VideoExtra ex; ex.pxi = nullptr; ex.backdrop = BLACK; VideoFrame v; videoRender(s.fb.data(), filterIndex("captureRF"), 0, 0, 0, 0, v, &ex);
      int chroma = 0; for (int x = 200; x < 600; x++) { uint32_t p = v.bgra[(size_t)200 * 852 + x]; chroma = std::max(chroma, std::max({R(p), G(p), B(p)}) - std::min({R(p), G(p), B(p)})); }
      check(chroma > 12, "RGB composite also makes artifact colour out of 1-pixel stripes");
      VideoExtra e1 = ex; e1.parity = 1; VideoFrame v1; videoRender(s.fb.data(), filterIndex("captureRF"), 0, 0, 0, 0, v1, &e1); check(v.bgra != v1.bgra, "RGB composite crawls with the frame parity too"); }
    // --- speed
    { Scene s; s.fill(0x22, SKY); for (const char* id : {"capture", "captureRF"}) { auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 10; i++) render(s, id, i & 1); double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 10; printf("%-10s %.1f ms per frame\n", id, ms); check(ms < 60, "fast enough for 60 fps on a slow build"); } }
    printf("%d checks, %d failures\n", total, fails); return fails != 0;
}
