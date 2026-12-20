#include "tapeprep.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace tp {

static const double BPS = 4800.0;

// ------------------------------------------------------------------------------------------------- helpers
static std::string fmt(const char* f, ...) { char b[512]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return b; }

static float peakOf(const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max(p, std::fabs(v)); return p; }
static std::vector<float> scaled(const std::vector<float>& x, float target) {      // scale to the given peak (gain capped at 40x so hiss is not blown up)
    float p = peakOf(x), g = p > 1e-6f ? std::min(target / p, 40.0f) : 1.0f; std::vector<float> o(x.size()); for (size_t i = 0; i < x.size(); i++) o[i] = x[i] * g; return o;
}
static std::vector<float> mixMono(const std::vector<std::vector<float>>& ch) {
    std::vector<float> o(ch[0].size(), 0.0f); float k = 1.0f / (float)ch.size(); for (const auto& c : ch) for (size_t i = 0; i < o.size(); i++) o[i] += c[i] * k; return o;
}

// ---------------------------------------------------------------------------------------------- resampling
// Windowed-sinc (Blackman, 16 lobes each side) through a lookup table; the cut-off drops when going down in rate.
std::vector<float> resample(const std::vector<float>& x, int from, int to) {
    if (from == to || x.empty()) return x;
    const int T = 16, RES = 256; static std::vector<float> K;
    if (K.empty()) { K.resize((size_t)(2 * T * RES + 2)); const double pi = 3.14159265358979323846;
        for (size_t i = 0; i < K.size(); i++) { double u = (double)i / RES - T, s = std::fabs(u) < 1e-12 ? 1.0 : std::sin(pi * u) / (pi * u), r = u / T, w = std::fabs(r) >= 1 ? 0.0 : 0.42 + 0.5 * std::cos(pi * r) + 0.08 * std::cos(2 * pi * r); K[i] = (float)(s * w); } }
    double step = (double)from / to, sc = std::min(1.0, (double)to / from) * 0.97; long n = (long)x.size(), m = (long)((double)n / step); std::vector<float> o((size_t)m);
    double reach = T / sc;
    for (long i = 0; i < m; i++) {
        double pos = (double)i * step; long a = (long)std::ceil(pos - reach), b = (long)std::floor(pos + reach); double acc = 0, wsum = 0;
        for (long j = a; j <= b; j++) { double u = ((double)j - pos) * sc + T, fi = u * RES; long k = (long)fi; if (k < 0 || k >= 2 * T * RES) continue; double w = K[k] + (K[k + 1] - K[k]) * (fi - (double)k); wsum += w; if (j >= 0 && j < n) acc += w * x[j]; }
        o[i] = (float)(wsum != 0 ? acc / wsum : 0);                                                          // normalised so the level (and the edges) stay put
    }
    return o;
}

// ---------------------------------------------------------------------------------------------- tape signal
// A lead-in is a steady 2400 Hz square wave: one transition per 4800 bit/s cell, at least minBits of them in a row.
Scan scanTape(const std::vector<float>& x, int rate, int minBits) {
    Scan sc; size_t n = x.size(); if (n < 100) return sc;
    std::vector<float> sub; for (size_t i = 0; i < n; i += 37) sub.push_back(std::fabs(x[i])); std::sort(sub.begin(), sub.end());
    float p99 = sub[std::min(sub.size() - 1, (size_t)(0.99 * (double)(sub.size() - 1)))]; if (p99 < 1e-4f) return sc;
    float thr = std::max(0.25f * p99, 1e-4f); double cell = (double)rate / BPS, lo = cell * 0.8, hi = cell * 1.2;
    double dc = 0, lastT = -1, runStart = -1, prev = 0; int state = 0, runLen = 0;
    auto endRun = [&]() { if (runLen >= minBits) { sc.time.push_back(runStart / rate); sc.bits.push_back(runLen + 1); } runLen = 0; runStart = -1; };
    for (size_t i = 0; i < n; i++) {
        double v = x[i]; dc += 0.01 * (v - dc); double w = v - dc; int ns = state; if (w > thr) ns = 1; else if (w < -thr) ns = -1;
        if (ns != state) {
            if (state != 0) {
                double tt = (double)i - 1 + (prev == w ? 0.0 : ((double)ns * thr - prev) / (w - prev));
                if (lastT >= 0) { double d = tt - lastT; if (d >= lo && d <= hi) { if (runStart < 0) runStart = lastT; runLen++; } else endRun(); }
                lastT = tt;
            }
            state = ns;
        }
        prev = w; if (lastT >= 0 && (double)i - lastT > cell * 6 && runStart >= 0) endRun();
    }
    endRun(); return sc;
}

// The pages the synthetic test BIOS reads (tools/mkstudybox.py page_bytes), plus 40 zero bytes and a non-zero tail so the last byte survives.
std::vector<uint8_t> selfTestPage(int p) {
    std::vector<uint8_t> b; b.push_back(0xC5); for (int i = 1; i < 24; i++) b.push_back((uint8_t)((p * 29 + i * 7 + 3) & 255));
    for (int i = 0; i < 40; i++) b.push_back(0);
    for (int i = 0; i < 100; i++) b.push_back((uint8_t)(((i * 37 + 11) | 1) & 255));
    return b;
}

// lead-in zeros, one 1 bit, then per byte a 0 start bit and 8 data bits MSB first
static std::vector<uint8_t> mfmBits(const std::vector<uint8_t>& payload, int lead) {
    std::vector<uint8_t> bits((size_t)lead + 1 + payload.size() * 9, 0); bits[(size_t)lead] = 1; size_t k = (size_t)lead + 1;
    for (uint8_t v : payload) { k++; for (int j = 7; j >= 0; j--) bits[k++] = (v >> j) & 1; } return bits;
}

struct Tape { std::vector<float> L, R; };

static Tape renderTape(const std::vector<std::vector<uint8_t>>& pages, const std::vector<float>& narr, int rate, bool each, double gap) {
    const int LEAD = 3000; double nl = (double)narr.size() / rate, t = 1.0, end = 0; struct P { double t; std::vector<uint8_t> bits; double len; }; std::vector<P> plan;
    for (const auto& pg : pages) { P p; p.bits = mfmBits(pg, LEAD); p.len = (double)p.bits.size() / BPS; p.t = t; plan.push_back(p); end = std::max(end, t + p.len); if (each) end = std::max(end, t + nl);
        t += (each ? std::max(p.len, nl) : p.len) + gap; }
    if (!each) end = std::max(end, nl);
    long N = (long)std::ceil((end + 1.0) * rate); Tape tp; tp.R.assign((size_t)N, 0.0f); tp.L.assign((size_t)N, 0.0f); const float AMP = 0.5f;
    for (const P& p : plan) {
        long s0 = std::max(0L, (long)std::floor((p.t - 0.01) * rate)), s1 = std::min(N, (long)std::ceil((p.t + p.len + 0.01) * rate)), pos = s0; int level = -1, prev = 0;
        auto edge = [&](double tt) { double x = tt * rate; long i = (long)std::floor(x); double fr = x - (double)i; for (; pos < i && pos < s1; pos++) tp.R[pos] = (float)level * AMP;
            if (i >= s0 && i < s1) { tp.R[i] = (float)level * (float)(2 * fr - 1) * AMP; pos = i + 1; } level = -level; };
        for (size_t m = 0; m < p.bits.size(); m++) { int b = p.bits[m]; if (prev == 0 && b == 0) edge(p.t + (double)m / BPS); if (b) edge(p.t + ((double)m + 0.5) / BPS); prev = b; }
        for (; pos < s1; pos++) tp.R[pos] = (float)level * AMP;
    }
    float y = 0; for (long i = 0; i < N; i++) { y += 0.6f * (tp.R[i] - y); tp.R[i] = y; }                    // limited head bandwidth (about 7 kHz)
    if (!narr.empty()) {
        std::vector<double> starts; if (each) for (const P& p : plan) starts.push_back(p.t); else starts.push_back(0.0);
        for (double st : starts) { long a = (long)std::llround(st * rate); for (size_t i = 0; i < narr.size() && a + (long)i < N; i++) tp.L[a + i] += narr[i]; }
        for (auto& v : tp.L) v = std::max(-1.0f, std::min(1.0f, v));
    }
    return tp;
}

static std::vector<uint8_t> wav16(const std::vector<float>& L, const std::vector<float>& R, int rate) {
    size_t n = L.size(); std::vector<uint8_t> o(44 + n * 4); auto p32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; i++) o[at + i] = (uint8_t)(v >> (8 * i)); }; auto p16 = [&](size_t at, uint16_t v) { o[at] = (uint8_t)v; o[at + 1] = (uint8_t)(v >> 8); };
    memcpy(&o[0], "RIFF", 4); p32(4, (uint32_t)(36 + n * 4)); memcpy(&o[8], "WAVEfmt ", 8); p32(16, 16); p16(20, 1); p16(22, 2); p32(24, (uint32_t)rate); p32(28, (uint32_t)rate * 4); p16(32, 4); p16(34, 16); memcpy(&o[36], "data", 4); p32(40, (uint32_t)(n * 4));
    auto q = [](float v) { double r = std::nearbyint((double)v * 32768.0); return (int16_t)std::max(-32768.0, std::min(32767.0, r)); };
    for (size_t i = 0; i < n; i++) { p16(44 + i * 4, (uint16_t)q(L[i])); p16(46 + i * 4, (uint16_t)q(R[i])); } return o;
}

// ------------------------------------------------------------------------------------------------------- prepare
bool prepare(const std::vector<uint8_t>& wavIn, const Options& opt, Result& res, w2s::Progress progress) {
    res = Result(); auto prog = [&](double f, const char* what) { return !progress || progress(f, what); }; auto fail = [&](const std::string& e) { res.ok = false; res.error = e; return false; };
    int rate = 0; std::vector<std::vector<float>> ch; std::string err; if (!prog(0.02, "Reading the recording...")) return fail("Cancelled.");
    if (!w2s::readWavFloat(wavIn, rate, ch, err)) return fail(err);
    if (ch[0].size() < 100) return fail("The WAV file is empty.");
    if (ch.size() > 2) ch.resize(2);
    std::string& log = res.report; log += fmt("%d Hz, %zu channel(s), %.1f s\n", rate, ch.size(), (double)ch[0].size() / rate);
    std::vector<Scan> scans; for (size_t c = 0; c < ch.size(); c++) {
        if (!prog(0.1 + 0.15 * (double)c, "Looking for the tape signal...")) return fail("Cancelled.");
        scans.push_back(scanTape(ch[c], rate)); log += fmt("channel %zu: %zu lead-in tone(s)\n", c + 1, scans[c].time.size()); }
    bool found = false; for (const Scan& s : scans) found |= !s.time.empty();
    int mode = opt.mode == 1 ? 1 : opt.mode == 2 ? 2 : (found ? 1 : 2);
    if (mode == 1 && !found) log += "WARNING: no tape signal was found, so the result will not convert either.\n";
    std::vector<float> L, R; int outRate = 44100;
    if (mode == 1) {
        size_t d = opt.dataChannel >= 0 ? std::min((size_t)opt.dataChannel, ch.size() - 1) : (ch.size() > 1 ? (scans[0].time.size() > scans[1].time.size() ? 0 : 1) : 0);
        if (!prog(0.4, "Fixing the recording...")) return fail("Cancelled.");
        outRate = std::max(rate, 44100); std::vector<float> data = rate < 44100 ? resample(ch[d], rate, 44100) : ch[d]; std::vector<float> other;
        if (ch.size() > 1) other = rate < 44100 ? resample(ch[1 - d], rate, 44100) : ch[1 - d]; else other.assign(data.size(), 0.0f);
        R = opt.level ? scaled(data, 0.9f) : data; L = other;
        log += fmt("Fix a recording: data from channel %zu%s, narration from %s.\n", d + 1, (d == 0 && ch.size() > 1) ? " (moved to the right)" : "", ch.size() > 1 ? fmt("channel %zu", 2 - d).c_str() : "nowhere (mono file, silent narration)");
        if (rate < 44100) log += fmt("Resampled from %d Hz to 44100 Hz.\n", rate);
    } else {
        if (!prog(0.4, "Building the tape...")) return fail("Cancelled.");
        std::vector<float> narr = mixMono(ch); if (rate != 44100) narr = resample(narr, rate, 44100); if (opt.normaliseNarration) narr = scaled(narr, 0.708f);
        std::vector<std::vector<uint8_t>> pages = opt.pageFiles; if (pages.empty()) for (int p = 0; p < std::max(1, std::min(12, opt.selfTestPages)); p++) pages.push_back(selfTestPage(p));
        for (size_t i = 0; i < pages.size(); i++) if (pages[i].empty()) return fail(fmt("Page file %zu is empty.", i + 1));
        Tape t = renderTape(pages, narr, 44100, opt.narrationEach, std::max(0.0, opt.gap)); L = t.L; R = t.R; res.expectedPages = (int)pages.size();
        log += fmt("Make a tape: %zu %s page(s), narration %s.\n", pages.size(), opt.pageFiles.empty() ? "self-test" : "file", opt.narrationEach ? "at the start of every page" : "once at the start");
        for (size_t i = 0; i < pages.size(); i++) if (pages[i].back() == 0) log += fmt("WARNING: page %zu ends in a zero byte; the converter cannot tell trailing zero bytes from the silence after the page and may cut them off.\n", i + 1);
        if (opt.pageFiles.empty()) log += "These are the test pages for the synthetic Study Box test BIOS, not lesson data.\n";
    }
    if (!prog(0.8, "Checking the result...")) return fail("Cancelled.");
    Scan out = scanTape(R, outRate); res.leadIns = (int)out.time.size(); res.modeUsed = mode;
    if (out.time.empty()) log += "CHECK FAILED: the right channel has no lead-in tone, so the converter will find no pages.\n";
    else if (res.expectedPages && res.leadIns != res.expectedPages) log += fmt("WARNING: wrote %d pages but the check found %d lead-in tones.\n", res.expectedPages, res.leadIns);
    else log += fmt("Check: %d lead-in tone(s) on the right channel; the converter should find %d page(s).\n", res.leadIns, res.leadIns);
    res.wav = wav16(L, R, outRate); res.ok = true; log += fmt("Result: stereo, %d Hz, 16-bit, %.1f s\n", outRate, (double)L.size() / outRate); prog(1.0, "Done."); return true;
}

}  // namespace tp
