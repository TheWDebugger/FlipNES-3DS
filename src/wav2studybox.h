// wav2studybox: turns a recording (.wav) of a Fukutake Study Box cassette into a .studybox tape image.
// Portable C++ (no Windows code): a port of tools/wav2studybox.py, used by File > Convert Study Box recording... and by tests/wav2sb.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace w2s {

struct Options {
    int dataChannel = -1;      // 0 = left, 1 = right, -1 = automatic (right for stereo; the other channel is tried if nothing is found)
    int audioChannel = -1;     // channel holding the narration, -1 = the channel that is not the data channel
    int leadinBits = 1500;     // shortest run of 0 bits that counts as a lead-in / page break
    bool flac = true;          // store the narration as FLAC (about 2-4x smaller than WAV) instead of WAV
};

struct Result {
    bool ok = false;
    std::string error;                 // when !ok
    std::string report;                // human readable log (one line per page)
    std::vector<uint8_t> studybox;     // the .studybox file
    int pages = 0, badPages = 0;       // badPages: pages with clock-rule errors or cut short
    long long dataBytes = 0;
};

// progress(fraction 0..1, what) is called now and then; returning false cancels the conversion.
typedef std::function<bool(double, const char*)> Progress;

bool convert(const std::vector<uint8_t>& wav, const Options& opt, Result& res, Progress progress = nullptr);

// Decodes every channel of a WAV file (PCM 8/16/24/32 bit or float) to floats in -1..1. Used by the WAV preparation code (tapeprep.cpp).
bool readWavFloat(const std::vector<uint8_t>& wav, int& rate, std::vector<std::vector<float>>& channels, std::string& error);

// Exposed for tests: mono 16-bit PCM -> FLAC file (fixed predictors + Rice coding, 4096-sample frames).
std::vector<uint8_t> encodeFlac(const std::vector<int16_t>& pcm, int rate);

}  // namespace w2s
