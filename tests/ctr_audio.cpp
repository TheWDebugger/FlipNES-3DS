// Runs the 3DS audio module (src/ctr/audio.cpp) against a mock DSP: the emulator side produces NES-sized frames of audio at
// the sample rate pacedRate() asks for, the DSP side plays audio at its fixed 32728 Hz, once per console refresh.
// From the very first frame on, the queue must not run dry, overflow, or drop samples, for NTSC and PAL and for slightly off refresh rates.
//   g++ -std=c++17 -Itests/shim3ds -Isrc tests/ctr_audio.cpp src/ctr/audio.cpp -o /tmp/ctr_audio && /tmp/ctr_audio
#include "ctr/audio.h"
#include <3ds.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

ndspWaveBuf* gq[64]; int gqn = 0; unsigned gUnderrunSamples = 0;
static double playPos = 0;
static void dspConsume(double n) {
    while (n > 0) {
        if (gqn == 0) { gUnderrunSamples += (unsigned)n; return; }
        ndspWaveBuf* b = gq[0]; b->status = NDSP_WBUF_PLAYING; double left = b->nsamples - playPos;
        if (n >= left) { n -= left; playPos = 0; b->status = NDSP_WBUF_DONE; memmove(gq, gq + 1, (gqn - 1) * sizeof(*gq)); gqn--; }
        else { playPos += n; n = 0; }
    }
}

static int run(double vblankHz, double nesFrameMs, int seconds, const char* label) {
    gqn = 0; playPos = 0; gUnderrunSamples = 0; ctraudio::stop(); ctraudio::start();
    double acc = 0, dt = 1000.0 / vblankHz, carry = 0; long vb = (long)(seconds * vblankHz); unsigned underruns = 0; int maxQ = 0, minQ = 1 << 30;
    std::vector<float> buf(4096, 0.25f);
    for (long v = 0; v < vb; v++) {
        acc += dt;
        for (int ran = 0; acc >= nesFrameMs && ran < 2; ran++) {
            double rate = ctraudio::pacedRate();              // what main.cpp hands to nes::setOutputRate before each frame
            carry += rate * nesFrameMs / 1000.0; int n = (int)carry; carry -= n;
            ctraudio::push(buf.data(), n); ctraudio::flush(); acc -= nesFrameMs;
        }
        if (acc > nesFrameMs * 2) acc = nesFrameMs * 2;
        unsigned before = gUnderrunSamples; dspConsume(ctraudio::RATE / vblankHz);
        { underruns += gUnderrunSamples - before; int q = ctraudio::queued(); maxQ = std::max(maxQ, q); minQ = std::min(minQ, q); }
    }
    bool ok = underruns == 0 && maxQ < 2600;
    printf("%-34s queue %4d..%4d samples, underruns: %u  %s\n", label, minQ, maxQ, underruns, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

int main() {
    int bad = 0;
    bad += run(59.8261, 16.64, 180, "NTSC on a 59.83 Hz console");
    bad += run(59.8261, 19.997, 180, "PAL on a 59.83 Hz console");
    bad += run(60.0, 16.64, 180, "NTSC, refresh 60.00 Hz");
    bad += run(59.5, 16.64, 180, "NTSC, refresh 59.50 Hz");
    bad += run(59.95, 16.64, 180, "NTSC, refresh 59.95 Hz");
    // clearing the queue (menu, state load, region change) must leave the module usable
    ctraudio::clear(); std::vector<float> one(500, 0.1f); ctraudio::push(one.data(), 500); ctraudio::flush();
    if (ctraudio::queued() != 500 + 1100) { printf("queued() after clear+push is %d, expected 1600 (1100 silence + 500)\n", ctraudio::queued()); bad++; }
    printf("%s\n", bad ? "FAIL" : "all ok");
    return bad ? 1 : 0;
}
