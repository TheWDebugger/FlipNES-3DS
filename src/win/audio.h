// Audio output: waveOut with a small adaptive ring buffer between the emulator and the sound card.
#pragma once
namespace audio {
bool start(int sampleRate, int latencyMs);
void stop();
void push(const float* s, int n);   // emulation side; n < 0 means "drop everything that is buffered"
void clear();
void setVolume(double v);           // 1.0 = 100%
void setMuted(bool m);
int rate();
bool running();
}
