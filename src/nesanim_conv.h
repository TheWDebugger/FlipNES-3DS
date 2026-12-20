// nesanim_conv: turns an animated GIF (256x240, drawn with a NES palette) plus an optional NSF tune and/or a .wav into a .nesanim file.
// Portable C++ (no Windows code). Needs the emulator core for the palette tables (nes::palPresetRGB) and wav2studybox.cpp / tapeprep.cpp for
// reading WAV files, resampling and FLAC encoding. Used by the Windows dialog (src/win/animconv.cpp), tools/nesanim_cli.cpp and the tests.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "nesanim.h"

namespace nanimconv {

// progress(fraction 0..1, what) is called now and then; returning false cancels the conversion.
typedef std::function<bool(double, const char*)> Progress;

struct PaletteCand { std::string id, name; uint32_t rgb[64] = {}; };           // rgb: 0x00RRGGBB
// Every palette FlipNES knows: the current one (if given), the original FlipNES palette, the generated NTSC palette and all presets.
std::vector<PaletteCand> standardCandidates(const uint32_t* current = nullptr, const char* currentId = "current", int ntscTint = 56, int ntscHue = 72);

struct PaletteScore { std::string id, name; double meanErr = 0, exactPct = 0; };   // meanErr: average colour distance (0..~441) over the pixels; exactPct: share of pixels that equal a palette colour
struct Detection {
    bool ok = false; std::string error;
    int width = 0, height = 0, frames = 0, gifLoops = -1;                  // gifLoops: -1 = the GIF has no loop extension (plays once), 0 = forever
    long distinctColors = 0; bool needsFit = false;
    std::vector<PaletteScore> ranking;                                      // best first
    std::string summary;                                                    // human readable
};
bool detectPalette(const std::vector<uint8_t>& gif, const std::vector<PaletteCand>& cands, Detection& out, Progress progress = nullptr);

enum Fit { FIT_REJECT = 0, FIT_FIT = 1, FIT_STRETCH = 2, FIT_CENTER = 3 };
//   reject   the GIF must be exactly 256x240
//   fit      scale (nearest neighbour) to fit inside 256x240 keeping the aspect ratio, black bars
//   stretch  scale (nearest neighbour) to fill 256x240
//   center   no scaling: crop or pad with black

struct Options {
    std::string paletteId;                       // "" or "auto": detect; otherwise the id of one of the candidates
    std::vector<PaletteCand> candidates;         // empty: standardCandidates()
    int fit = FIT_FIT;
    int loopMode = nanim::LOOP_AUDIO_ONCE;       // see nesanim.h
    int loopCount = 0;                           // 0 = forever, -1 = as the GIF says, N = N times
    bool fixDelays = true;                       // GIF delays of 0 or 1 (1/100 s) play as 10/100 s, as web browsers do
    int keyInterval = 30;                        // a complete picture at least every this many frames (seek cost / robustness)
    std::vector<uint8_t> nsf; int nsfSong = 0;   // 0 = the tune's own start song
    std::vector<uint8_t> wav; bool flac = true; int pcmRate = 0; bool normalize = false;   // pcmRate: 0 = keep, else resample down to at most this
    int region = -1;                             // -1 = automatic (PAL for PAL-only NSFs), 0 NTSC, 1 PAL
    std::string title, meta;
    bool embedPalette = true;
};

struct Result {
    bool ok = false; std::string error, report;
    std::vector<uint8_t> file;                   // the .nesanim
    int frames = 0, palMatch = 0; std::string paletteId; double seconds = 0;
    Detection detection;
};
bool convert(const std::vector<uint8_t>& gif, const Options& opt, Result& res, Progress progress = nullptr);

}  // namespace nanimconv
