// tapeprep: gets a .wav ready for the Study Box converter (wav2studybox).
//   Fix a tape recording: put the data signal on the right channel, the narration on the left, level it, resample low rates to 44.1 kHz.
//   Make a tape from a sound: the sound becomes the narration (left); a generated 4800 bit/s MFM data channel (right) carries pages.
// Portable C++ (no Windows code). Port of the logic that was prototyped in the HTML tool; tested by tests/test_tapeprep.py.
#pragma once
#include "wav2studybox.h"

namespace tp {

struct Options {
    int mode = 0;                      // 0 = automatic (fix when a tape signal is found, otherwise make), 1 = fix a recording, 2 = make a tape
    int dataChannel = -1;              // fix: 0 = left, 1 = right, -1 = the channel with more lead-in tones
    bool level = true;                 // fix: scale the data channel to a 90% peak
    bool narrationEach = true;         // make: play the narration at the start of every page (false: once, at the start of the tape)
    bool normaliseNarration = true;    // make: scale the narration to -3 dB
    double gap = 0.25;                 // make: seconds between pages
    int selfTestPages = 6;             // make: how many built-in self-test pages (the synthetic test BIOS reads 6)
    std::vector<std::vector<uint8_t>> pageFiles;   // make: when not empty, these replace the self-test pages (one entry per page)
};

struct Result {
    bool ok = false;
    std::string error, report;
    int modeUsed = 0;                  // 1 = fixed a recording, 2 = made a tape
    int leadIns = 0;                   // lead-in tones found on the right channel of the result (= pages the converter should find)
    int expectedPages = 0;             // make: pages written
    std::vector<uint8_t> wav;          // the 16-bit stereo WAV
};

struct Scan { std::vector<double> time; std::vector<int> bits; };   // lead-in tones: start (seconds) and length (bits)

bool prepare(const std::vector<uint8_t>& wav, const Options& opt, Result& res, w2s::Progress progress = nullptr);

// building blocks (exposed for tests)
Scan scanTape(const std::vector<float>& x, int rate, int minBits = 1500);
std::vector<uint8_t> selfTestPage(int p);
std::vector<float> resample(const std::vector<float>& x, int from, int to);

}  // namespace tp
