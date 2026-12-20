// Checks the 3DS picture blitter (src/ctr/video.cpp) on a PC: every screen pixel must come from the right NES pixel, and the
// 3DS's rotated column-major framebuffer layout must be respected.
//   g++ -std=c++17 -Isrc tests/ctr_video.cpp src/ctr/video.cpp -o /tmp/ctr_video && /tmp/ctr_video
#include "ctr/video.h"
#include <cstdio>
#include <vector>
using namespace ctrvideo;

static uint16_t to565(uint32_t c) { unsigned r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255; return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)); }

int main() {
    std::vector<uint32_t> fb(256 * 240);
    for (int y = 0; y < 240; y++) for (int x = 0; x < 256; x++) fb[y * 256 + x] = 0xff000000u | (uint32_t)(y * 256 / 240 * 3 + 7) << 16 | (uint32_t)(x) << 8 | (uint32_t)((x * 5 + y * 3) & 255);
    int bad = 0, checked = 0;
    for (int size = 0; size < SZ_COUNT; size++) for (int ov = 0; ov < 2; ov++) {
        std::vector<uint16_t> dst(SCR_W * SCR_H, 0xabcd);        // garbage: every pixel has to be overwritten
        blit(fb.data(), dst.data(), size, ov != 0);
        Layout l = layoutFor(size, ov != 0);
        for (int y = 0; y < SCR_H; y++) for (int x = 0; x < SCR_W; x++) {
            uint16_t got = dst[x * SCR_H + (SCR_H - 1 - y)];      // the 3DS reads column by column, each column bottom to top
            uint16_t want;
            if (x < l.ox || x >= l.ox + l.dw) want = 0;           // black side bars
            else { int sx = (x - l.ox) * 256 / l.dw, sy = l.srcY0 + y * l.srcH / SCR_H; want = to565(fb[sy * 256 + sx]); }
            checked++; if (got != want) { if (bad++ < 5) printf("size %d overscan %d: pixel (%d,%d) is %04x, expected %04x\n", size, ov, x, y, got, want); }
        }
    }
    // the corners of the NES picture land on the corners of the picture area (native size, no overscan)
    std::vector<uint16_t> dst(SCR_W * SCR_H);
    blit(fb.data(), dst.data(), SZ_NATIVE, false);
    if (dst[72 * 240 + 239] != to565(fb[0])) { printf("top-left corner is wrong\n"); bad++; }
    if (dst[(72 + 255) * 240 + 0] != to565(fb[239 * 256 + 255])) { printf("bottom-right corner is wrong\n"); bad++; }
    printf("%s: %d pixels checked in %d modes\n", bad ? "FAIL" : "ok", checked, SZ_COUNT * 2);
    return bad ? 1 : 0;
}
