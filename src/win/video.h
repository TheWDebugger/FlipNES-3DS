// Display filters ported from FlipNES (stage 1 = colour effects, stage 2 = 3x3 sub-pixel masks) and a software scaler.
#pragma once
#include <cstdint>
#include <vector>

struct FlipSettings {
    int bri = 0, con = 0, col = 48, hue = 0, str = 100; int pat = 1; /*0 b2, 1 b4, 2 b8, 3 checker*/ bool d3 = false;
    uint32_t paper = 0xffffff, k = 0x0e0e0e, r = 0xff2a2a, b = 0x0a39ff, g = 0x14a83a, y = 0xffd21f;   // 0xRRGGBB
    void clean();
};
extern FlipSettings FN;

struct FilterDef { const char* id; const char* name; int stage1; int mask; bool soft; int capture; };   // capture: 0 none, 1 capture card, 2 capture card + NTSC composite (RF look)
extern const FilterDef FILTERS[];
int filterCount();
int filterIndex(const char* id);

struct VideoFrame { int w = 0, h = 0; std::vector<uint32_t> bgra; bool soft = false; double aspect = 0; /* > 0: display aspect of the whole frame (the capture filters bake black side bars in) */ };
// Extra machine state the capture-card filters need (the raw palette indices for the NTSC composite stage).
struct VideoExtra { const uint16_t* pxi = nullptr; uint32_t backdrop = 0xFF000000u; int backdropIdx = 0x0f, parity = 0; };
// fb: 256x240, 0xAABBGGRR. Produces the filtered, cropped picture as BGRA (ready for a Windows DIB).
void videoRender(const uint32_t* fb, int filter, int cropL, int cropT, int cropR, int cropB, VideoFrame& out, const VideoExtra* ex = nullptr);
// Stage-1 picture only (256x240, 0xAABBGGRR): what screenshots and GIFs record.
void videoStage1(const uint32_t* fb, int filter, std::vector<uint32_t>& out);
bool videoIsCapture(int filter);      // these filters render a different picture size (852x480, with side bars) and ignore the overscan crop
void scaleBilinear(const uint32_t* src, int sw, int sh, uint32_t* dst, int dw, int dh, bool sharp);
