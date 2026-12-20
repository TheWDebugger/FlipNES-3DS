#include "video.h"
#include <cstring>

namespace ctrvideo {

const char* sizeName(int size) { return size == SZ_43 ? "4:3 (320x240)" : size == SZ_FILL ? "Fill (400x240)" : "1:1 (256x240)"; }

Layout layoutFor(int size, bool overscan) {
    Layout l;
    l.dw = size == SZ_FILL ? 400 : size == SZ_43 ? 320 : 256;
    l.ox = (SCR_W - l.dw) / 2;
    l.srcY0 = overscan ? 8 : 0;          // overscan: hide the 8 top and bottom lines that TVs used to cut off
    l.srcH = overscan ? 224 : 240;
    return l;
}

static inline uint16_t to565(uint32_t c) {      // 0xAABBGGRR -> RGB565
    return (uint16_t)(((c & 0xf8) << 8) | ((c >> 5) & 0x7e0) | ((c >> 19) & 0x1f));
}

static int curSize = -1, curOver = -1;
static uint16_t colMap[SCR_W];          // source column for each screen column of the picture
static int rowOff[SCR_H];               // source row * 256 for each screen row

static void buildMaps(int size, bool overscan) {
    if (size == curSize && (int)overscan == curOver) return;
    Layout l = layoutFor(size, overscan);
    for (int x = 0; x < l.dw; x++) colMap[x] = (uint16_t)(x * 256 / l.dw);
    for (int y = 0; y < SCR_H; y++) rowOff[y] = (l.srcY0 + y * l.srcH / SCR_H) * 256;
    curSize = size; curOver = overscan;
}

void blit(const uint32_t* fb, uint16_t* dst, int size, bool overscan) {
    buildMaps(size, overscan);
    Layout l = layoutFor(size, overscan);
    if (l.ox > 0) {
        memset(dst, 0, (size_t)l.ox * SCR_H * 2);
        memset(dst + (size_t)(l.ox + l.dw) * SCR_H, 0, (size_t)(SCR_W - l.ox - l.dw) * SCR_H * 2);
    }
    for (int x = 0; x < l.dw; x++) {
        uint16_t* col = dst + (size_t)(l.ox + x) * SCR_H;
        const uint32_t* s = fb + colMap[x];
        for (int y = 0; y < SCR_H; y++) col[SCR_H - 1 - y] = to565(s[rowOff[y]]);
    }
}

}
