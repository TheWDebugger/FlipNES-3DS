#include "audio.h"
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace audio {
static const int NB = 6;
static HWAVEOUT hwo = nullptr; static WAVEHDR hdr[NB]; static std::vector<int16_t> bufs[NB];
static HANDLE evt = nullptr, thr = nullptr; static std::atomic<bool> quit{false};
static std::mutex mu; static std::vector<float> ring; static size_t rmask = 0; static double rp = 0, target = 0; static long long wc = 0;
static float last = 0; static bool starving = true; static double vol = 1; static std::atomic<bool> muted{false}; static int sr = 0, blockFrames = 0;

void setVolume(double v) { vol = v; }
void setMuted(bool m) { muted = m; }
int rate() { return sr; }
bool running() { return hwo != nullptr; }
void clear() { std::lock_guard<std::mutex> l(mu); rp = (double)wc; starving = true; last = 0; }
void push(const float* s, int n) {
    if (n < 0) { clear(); return; }
    if (!hwo || !n) return; std::lock_guard<std::mutex> l(mu);
    for (int i = 0; i < n; i++) ring[(size_t)(wc++) & rmask] = s[i];
    double maxFill = target * 3 + 4096; if (wc - rp > maxFill) rp = (double)wc - target;
}
static void pull(int16_t* out, int frames) {
    std::lock_guard<std::mutex> l(mu); double fill = (double)wc - rp;
    if (starving && fill >= target * 0.75) starving = false;
    double ratio = 1.0 + std::max(-0.03, std::min(0.03, (fill - target) / (target * 12)));
    float v = (float)(muted ? 0 : vol);
    for (int i = 0; i < frames; i++) {
        if (!starving && rp + 1 < (double)wc) { long long k = (long long)rp; double f = rp - k; float a = ring[(size_t)k & rmask], b = ring[(size_t)(k + 1) & rmask]; last = a + (b - a) * (float)f; rp += ratio; }
        else { last *= 0.995f; if (rp + 1 >= (double)wc) starving = true; }
        float x = last * v; x = x > 1 ? 1 : x < -1 ? -1 : x; int16_t s = (int16_t)(x * 32000); out[i * 2] = s; out[i * 2 + 1] = s;
    }
}
static DWORD WINAPI worker(LPVOID) {
    while (!quit) {
        WaitForSingleObject(evt, 20);
        for (int i = 0; i < NB && !quit; i++) {
            if (!(hdr[i].dwFlags & WHDR_DONE)) continue;
            pull(bufs[i].data(), blockFrames); hdr[i].dwFlags &= ~WHDR_DONE; waveOutWrite(hwo, &hdr[i], sizeof(WAVEHDR));
        }
    }
    return 0;
}
bool start(int sampleRate, int latencyMs) {
    stop(); sr = sampleRate; blockFrames = sampleRate / 100; size_t sz = 1; while (sz < (size_t)sampleRate) sz <<= 1; ring.assign(sz * 2, 0.f); rmask = ring.size() - 1; wc = 0; rp = 0; starving = true; last = 0;
    target = latencyMs * sampleRate / 1000.0;
    WAVEFORMATEX wf = {}; wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = sampleRate; wf.wBitsPerSample = 16; wf.nBlockAlign = 4; wf.nAvgBytesPerSec = sampleRate * 4;
    evt = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (waveOutOpen(&hwo, WAVE_MAPPER, &wf, (DWORD_PTR)evt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) { hwo = nullptr; CloseHandle(evt); evt = nullptr; return false; }
    for (int i = 0; i < NB; i++) { bufs[i].assign((size_t)blockFrames * 2, 0); ZeroMemory(&hdr[i], sizeof(WAVEHDR)); hdr[i].lpData = (LPSTR)bufs[i].data(); hdr[i].dwBufferLength = (DWORD)(bufs[i].size() * 2); waveOutPrepareHeader(hwo, &hdr[i], sizeof(WAVEHDR)); hdr[i].dwFlags |= WHDR_DONE; }
    quit = false; thr = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr); SetEvent(evt); return true;
}
void stop() {
    if (!hwo) return; quit = true; if (evt) SetEvent(evt); if (thr) { WaitForSingleObject(thr, 1000); CloseHandle(thr); thr = nullptr; }
    waveOutReset(hwo); for (int i = 0; i < NB; i++) waveOutUnprepareHeader(hwo, &hdr[i], sizeof(WAVEHDR)); waveOutClose(hwo); hwo = nullptr; if (evt) { CloseHandle(evt); evt = nullptr; }
}
}
