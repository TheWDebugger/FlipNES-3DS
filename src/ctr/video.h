// FlipNES for the Nintendo 3DS: converts the emulator's 256x240 picture into the top screen's framebuffer.
// Pure C++ (no libctru), so it can be unit-tested on a PC.
#pragma once
#include <cstdint>

namespace ctrvideo {

constexpr int SCR_W = 400, SCR_H = 240;      // top screen, in the orientation the player sees it

enum SizeMode { SZ_NATIVE = 0, SZ_43 = 1, SZ_FILL = 2, SZ_COUNT = 3 };
const char* sizeName(int size);

struct Layout { int ox, dw, srcY0, srcH; };  // first screen column, width in screen columns, first source row, source rows shown
Layout layoutFor(int size, bool overscan);

// fb:  256x240 pixels, 0xAABBGGRR (the core's format).
// dst: the top screen framebuffer in RGB565. The 3DS stores it rotated: column by column, starting at the left, and
//      each column runs from the bottom of the screen up, so pixel (x, y) is dst[x * 240 + (239 - y)].
// Every one of the 400x240 pixels is written (borders become black), so a double-buffered screen never shows stale data.
void blit(const uint32_t* fb, uint16_t* dst, int size, bool overscan);

}
