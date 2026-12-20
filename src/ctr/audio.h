// FlipNES for the Nintendo 3DS: mono sound through the DSP (ndsp).
#pragma once

namespace ctraudio {
constexpr double RATE = 32728.0;    // the DSP's native sample rate
bool start();                       // false when the DSP firmware is missing (dspfirm.cdc): the emulator then runs silently
void stop();
bool active();
void push(const float* s, int n);   // emulator side: n < 0 means "drop everything that is buffered"
void flush();                       // call after every emulated frame: hands the collected samples to the DSP
int  queued();                      // samples waiting to be played
void clear();
void setVolume(double v);           // 0..1
// Sample rate to hand to the emulator for the next frame. It keeps the DSP's queue about three frames long by nudging the
// rate by at most 0.6%, which absorbs the small differences between the console's 59.83 Hz refresh, the NES frame rate
// and the DSP's own clock.
double pacedRate();
}
