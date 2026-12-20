#include "audio.h"
#include <3ds.h>
#include <cstring>

namespace ctraudio {

static const int NB = 6, CAP = 1536;      // six wave buffers of up to 1536 samples (a frame is about 550)
static bool ok = false;
static ndspWaveBuf wb[NB];
static s16* pcm = nullptr;                // NB * CAP samples in linear memory (the DSP reads them directly)
static int cur = 0, fill = 0;
static double vol = 1.0;

static bool isFree(int i) { return wb[i].status == NDSP_WBUF_FREE || wb[i].status == NDSP_WBUF_DONE; }

static void applyMix() {
    if (!ok) return;
    float mix[12] = {0}; mix[0] = mix[1] = (float)vol;
    ndspChnSetMix(0, mix);
}

// A short stretch of silence queued first gives the DSP a cushion to play while the emulator catches up: after a start, a menu
// visit or a state load the queue would otherwise be empty and the rate control needs several seconds to fill it.
void flush();
static const int PRIME = 1100;
static void prime() {
    memset(pcm + cur * CAP, 0, sizeof(s16) * PRIME);
    fill = PRIME; flush();
}

bool start() {
    if (ok) return true;
    if (R_FAILED(ndspInit())) return false;
    pcm = (s16*)linearAlloc(sizeof(s16) * NB * CAP);
    if (!pcm) { ndspExit(); return false; }
    memset(pcm, 0, sizeof(s16) * NB * CAP);
    ndspSetOutputMode(NDSP_OUTPUT_MONO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, (float)RATE);
    ndspChnSetFormat(0, NDSP_FORMAT_MONO_PCM16);
    memset(wb, 0, sizeof wb);
    for (int i = 0; i < NB; i++) { wb[i].data_pcm16 = pcm + i * CAP; wb[i].status = NDSP_WBUF_DONE; }
    cur = 0; fill = 0; ok = true;
    applyMix();
    prime();
    return true;
}

void stop() {
    if (!ok) return;
    ndspChnWaveBufClear(0);
    ndspExit();
    linearFree(pcm); pcm = nullptr; ok = false;
}

bool active() { return ok; }

void clear() {
    if (!ok) return;
    ndspChnWaveBufClear(0);
    for (int i = 0; i < NB; i++) wb[i].status = NDSP_WBUF_DONE;
    cur = 0; fill = 0;
    prime();
}

void push(const float* s, int n) {
    if (!ok) return;
    if (n < 0) { clear(); return; }
    if (!isFree(cur)) return;                 // every buffer is still queued: drop the samples rather than fall behind
    s16* out = pcm + cur * CAP;
    for (int i = 0; i < n && fill < CAP; i++) {
        float x = s[i]; x = x > 1.f ? 1.f : x < -1.f ? -1.f : x;
        out[fill++] = (s16)(x * 32000.f);
    }
}

void flush() {
    if (!ok || fill == 0) return;
    wb[cur].nsamples = fill;
    DSP_FlushDataCache(pcm + cur * CAP, fill * sizeof(s16));
    ndspChnWaveBufAdd(0, &wb[cur]);
    fill = 0;
    for (int k = 1; k <= NB; k++) { int i = (cur + k) % NB; if (isFree(i)) { cur = i; return; } }
}

int queued() {
    if (!ok) return 0;
    int n = 0;
    for (int i = 0; i < NB; i++) if (wb[i].status == NDSP_WBUF_QUEUED || wb[i].status == NDSP_WBUF_PLAYING) n += (int)wb[i].nsamples;
    return n;
}

double pacedRate() {
    const double target = 1600;
    double adj = (target - queued()) / target; adj = adj > 1 ? 1 : adj < -1 ? -1 : adj;
    return RATE * (1.0 + 0.006 * adj);
}

void setVolume(double v) { vol = v < 0 ? 0 : v > 1 ? 1 : v; applyMix(); }

}
