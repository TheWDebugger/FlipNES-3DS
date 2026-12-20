// wav2studybox in C++ - a port of tools/wav2studybox.py (read that file's header for what the decoder does and its honest limits).
// Differences from the Python tool: the narration can only come from a channel of the same file (no --audio-file), and FLAC is encoded here
// (fixed predictors + Rice codes) so that no ffmpeg is needed.
#include "wav2studybox.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace w2s {

static const double BPS = 4800.0;

// ------------------------------------------------------------------------------------------------------------ WAV
struct Wav {
    int rate = 0, ch = 0, bits = 0, tag = 0; size_t frames = 0; const uint8_t* data = nullptr;
    std::string error;
    static uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
    static uint32_t u16(const uint8_t* p) { return p[0] | p[1] << 8; }
    bool parse(const std::vector<uint8_t>& d) {
        if (d.size() < 12 || memcmp(d.data(), "RIFF", 4) || memcmp(d.data() + 8, "WAVE", 4)) { error = "That is not a RIFF/WAVE file."; return false; }
        size_t p = 12; bool haveFmt = false; size_t dpos = 0, dlen = 0; bool haveData = false; int ext = 0;
        while (p + 8 <= d.size()) {
            uint32_t ln = u32(&d[p + 4]); size_t body = p + 8;
            if (!memcmp(&d[p], "fmt ", 4) && body + 16 <= d.size()) {
                tag = u16(&d[body]); ch = u16(&d[body + 2]); rate = (int)u32(&d[body + 4]); bits = u16(&d[body + 14]); haveFmt = true;
                ext = (ln >= 26 && body + 26 <= d.size()) ? (int)u16(&d[body + 24]) : 0;
            } else if (!memcmp(&d[p], "data", 4)) {
                size_t l = ln; if (ln == 0 || ln == 0xFFFFFFFFu || body + l > d.size()) l = d.size() - body;   // streamed / truncated files
                dpos = body; dlen = l; haveData = true; break;
            }
            p = body + ln + (ln & 1);
        }
        if (!haveFmt || !haveData) { error = "No fmt/data chunk found in the WAV file."; return false; }
        if (tag == 0xFFFE && ext) tag = ext;
        if (!((tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (tag == 3 && (bits == 32 || bits == 64)))) {
            error = "Unsupported WAV encoding (format " + std::to_string(tag) + ", " + std::to_string(bits) + " bit). Use PCM or float."; return false;
        }
        if (ch < 1 || rate < 1000) { error = "The WAV file has no channels or an impossible sample rate."; return false; }
        frames = dlen / ((size_t)(bits / 8) * ch); data = d.data() + dpos;
        return true;
    }
    float at(int c, size_t i) const {
        size_t bps = bits / 8; const uint8_t* q = data + (i * ch + c) * bps;
        if (tag == 1) {
            if (bits == 16) return (float)(int16_t)(q[0] | q[1] << 8) / 32768.0f;
            if (bits == 8) return ((float)q[0] - 128.0f) / 128.0f;
            if (bits == 24) { int32_t v = (q[0] | q[1] << 8 | q[2] << 16) << 8 >> 8; return (float)v / 8388608.0f; }
            int32_t v; memcpy(&v, q, 4); return (float)((double)v / 2147483648.0);
        }
        if (bits == 32) { float f; memcpy(&f, q, 4); return f; }
        double f; memcpy(&f, q, 8); return (float)f;
    }
    void chunk(int c, size_t lo, size_t hi, std::vector<float>& out) const { out.resize(hi - lo); for (size_t i = lo; i < hi; i++) out[i - lo] = at(c, i); }
    std::vector<int16_t> pcm16(int c) const {
        std::vector<int16_t> o(frames);
        for (size_t i = 0; i < frames; i++) {
            if (tag == 1 && bits == 16) { const uint8_t* q = data + (i * ch + c) * 2; o[i] = (int16_t)(q[0] | q[1] << 8); }
            else { double v = std::nearbyint((double)at(c, i) * 32768.0); o[i] = (int16_t)std::max(-32768.0, std::min(32767.0, v)); }
        }
        return o;
    }
};

// -------------------------------------------------------------------------------------------------- edge finding
// centred moving average with the same length (the edges use what is available)
static void mavg(const std::vector<float>& x, double wd, std::vector<float>& out) {
    int w = std::max(1, (int)wd); long n = (long)x.size(); std::vector<double> c(n + 1, 0.0);
    for (long i = 0; i < n; i++) c[i + 1] = c[i] + (double)x[i];
    out.resize(n);
    for (long i = 0; i < n; i++) { long lo = std::min(std::max(i - w / 2, 0L), n), hi = std::min(std::max(i + (w - w / 2), 0L), n); out[i] = (float)((c[hi] - c[lo]) / (double)std::max(hi - lo, 1L)); }
}

// Positions (float, relative to the chunk) where the signal crosses its own zero line, noise-proofed by a Schmitt trigger.
static void edgesChunk(const std::vector<float>& x, double rate, float floor_, std::vector<double>& out) {
    long n = (long)x.size(); if (n < 8) return;
    std::vector<float> avg, y(n), ay(n), env; mavg(x, 0.05 * rate, avg);
    for (long i = 0; i < n; i++) { y[i] = x[i] - avg[i]; ay[i] = std::fabs(y[i]); }                       // remove DC offset and slow drift
    mavg(ay, 0.02 * rate, env);                                                                          // follow level changes
    std::vector<int8_t> state(n); long last = 0; std::vector<int8_t> mark(n);
    for (long i = 0; i < n; i++) { float thr = std::max(0.3f * env[i], floor_); mark[i] = (int8_t)((y[i] > thr) - (y[i] < -thr)); }
    for (long i = 0; i < n; i++) { if (mark[i] != 0) last = i; state[i] = mark[last]; }
    std::vector<long> flips, zc;
    for (long i = 1; i < n; i++) if (state[i] != state[i - 1] && state[i] != 0 && state[i - 1] != 0) flips.push_back(i);   // +1 <-> -1 only
    if (flips.empty()) return;
    for (long j = 0; j + 1 < n; j++) if ((y[j + 1] > 0) != (y[j] > 0)) zc.push_back(j);                  // zero crossing between j and j+1
    size_t zp = 0; long prev = -1;
    for (long f : flips) {
        while (zp < zc.size() && zc[zp] < f) zp++;                                                       // zp = searchsorted(zc, f)
        if (zp == 0) continue;                                                                           // no crossing before this flip
        long j = zc[zp - 1];
        if (j >= prev) out.push_back((double)j + (double)(y[j] / (y[j] - y[j + 1])));                    // the crossing must lie after the previous flip
        prev = f;
    }
}

static bool findEdges(const Wav& w, int ch, std::vector<double>& out, const std::function<bool(double)>& prog) {
    double rate = w.rate; size_t N = w.frames, pad = (size_t)(0.25 * rate), step = (size_t)(60.0 * rate); if (!step) step = 1;
    size_t stride = N < 40000000 ? 37 : 97; std::vector<float> sub;
    for (size_t i = 0; i < N; i += stride) sub.push_back(std::fabs(w.at(ch, i)));
    if (sub.empty()) return true;
    std::sort(sub.begin(), sub.end());
    double v = 0.99 * (double)(sub.size() - 1); size_t lo = (size_t)v, hi = std::min(lo + 1, sub.size() - 1); double p99 = sub[lo] + (double)(sub[hi] - sub[lo]) * (v - (double)lo);
    float floor_ = (float)std::max(0.08 * p99, 1e-4);                                                    // below this nothing is a transition
    std::vector<float> x; std::vector<double> t;
    for (size_t start = 0; start < N; start += step) {
        if (!prog((double)start / (double)N)) return false;
        size_t end = std::min(N, start + step), l = start > pad ? start - pad : 0, h = std::min(N, end + pad);
        w.chunk(ch, l, h, x); t.clear(); edgesChunk(x, rate, floor_, t);
        for (double e : t) { double a = e + (double)l; if (a >= (double)start && a < (double)end) out.push_back(a); }
    }
    return true;
}

// ----------------------------------------------------------------------------------------------------- MFM decode
struct Page { double lead = 0, data = 0; std::vector<uint8_t> bytes; int leadBits = 0, clockErr = 0, frameErr = 0; std::string cut, note; };

static std::vector<Page> decode(const std::vector<double>& te, double rate, int leadinBits) {
    std::vector<Page> pages; long E = (long)te.size(); if (E < 100) return pages;
    long m = E - 1; double H0 = rate / BPS / 2;
    std::vector<double> dt(m), est(m), good0(m);
    for (long i = 0; i < m; i++) {
        dt[i] = te[i + 1] - te[i]; double n0 = std::nearbyint(dt[i] / H0);
        bool g = n0 >= 2 && n0 <= 4 && std::fabs(dt[i] / H0 - n0) < 0.4; good0[i] = g; est[i] = g ? dt[i] / std::max(n0, 1.0) : 0.0;
    }
    std::vector<double> cn(m + 1, 0.0), cd(m + 1, 0.0);                                                  // 129-wide box sums (np.convolve 'same')
    for (long i = 0; i < m; i++) { cn[i + 1] = cn[i] + est[i]; cd[i + 1] = cd[i] + good0[i]; }
    std::vector<double> H(m); std::vector<int> n(m); std::vector<uint8_t> good(m);
    for (long i = 0; i < m; i++) {
        long lo = std::max(0L, i - 64), hi = std::min(m, i + 65); double num = cn[hi] - cn[lo], den = cd[hi] - cd[lo];
        double h = den > 8 ? num / std::max(den, 1.0) : H0;                                              // local tape speed (half cell, in samples)
        H[i] = std::min(std::max(h, 0.8 * H0), 1.2 * H0);
        double r = dt[i] / H[i]; double nr = std::nearbyint(r); n[i] = (int)nr; good[i] = nr >= 2 && nr <= 4 && std::fabs(r - nr) < 0.35;
    }
    std::vector<std::pair<long, long>> runs;                                                             // tone[j] = good && n==2 for j in [s, e)
    for (long i = 0; i < m;) {
        if (good[i] && n[i] == 2) { long s = i; while (i < m && good[i] && n[i] == 2) i++; if (i - s + 1 >= leadinBits) runs.push_back({s, i}); } else i++;
    }
    for (size_t ri = 0; ri < runs.size(); ri++) {
        long s = runs[ri].first, e = runs[ri].second;
        if (e >= m || !good[e] || n[e] != 3) continue;                                                   // the lead-in must end in the single 1 bit
        Page pg; double T = 2.0 * H[e]; pg.lead = te[s]; pg.data = te[e + 1] + T / 2; pg.leadBits = (int)(e - s + 2);
        long last = ri + 1 < runs.size() ? runs[ri + 1].first : E - 1, stop = last, bad = -1;
        for (long i = e + 1; i < last; i++) if (!good[i]) { bad = i; break; }
        if (bad >= 0) {
            stop = bad; double gap = dt[stop] / H[stop];
            if (gap > 50) pg.note = "ends in silence";                                                   // the signal stopped: a normal end of a page
            else { char b[96]; snprintf(b, sizeof b, "unreadable transition spacing %.2f s into the data", (te[stop] - te[e + 1]) / rate); pg.cut = b; }
        }
        long cnt = stop - (e + 1);                                                                       // intervals e+1 .. stop-1
        if (cnt + 1 < 3) { pages.push_back(pg); continue; }
        std::vector<long> p(cnt + 1); p[0] = 0; for (long i = 0; i < cnt; i++) p[i + 1] = p[i] + n[e + 1 + i];
        long M = p[cnt] / 2 + 1; std::vector<uint8_t> bits(M, 0), clk(M + 1, 0);
        for (long v : p) { if (v % 2 == 0) bits[v / 2] = 1; else clk[(v + 1) / 2] = 1; }                 // a transition in the middle of a cell = 1
        for (long k = 1; k < M; k++) { uint8_t expect = (bits[k - 1] == 0 && bits[k] == 0); if (clk[k] != expect) pg.clockErr++; }   // MFM rule check
        std::vector<uint8_t> pay(bits.begin() + 1, bits.end()); size_t r = pay.size() % 9;
        if (r) { bool any = false; for (size_t i = pay.size() - r; i < pay.size(); i++) any |= pay[i] != 0; if (any) pay.resize(pay.size() + 9 - r, 0); }   // a last byte cut short: the missing cells were 0s
        size_t nb = pay.size() / 9;
        for (size_t b = 0; b < nb; b++) if (pay[b * 9] != 0) { nb = b; pg.frameErr = 1; if (pg.cut.empty()) pg.cut = "framing error (start bit was not 0) at byte " + std::to_string(b); break; }
        for (size_t b = 0; b < nb; b++) { int v = 0; for (int j = 1; j <= 8; j++) v = v << 1 | pay[b * 9 + j]; pg.bytes.push_back((uint8_t)v); }
        pages.push_back(pg);
    }
    return pages;
}

// ------------------------------------------------------------------------------------------------------ FLAC encoder
namespace {
struct BitW {
    std::vector<uint8_t> b; uint64_t acc = 0; int n = 0;
    void put(uint64_t v, int bits) { while (bits > 0) { int take = std::min(bits, 32); uint64_t part = (v >> (bits - take)) & (((uint64_t)1 << take) - 1); acc = acc << take | part; n += take; bits -= take; while (n >= 8) { b.push_back((uint8_t)(acc >> (n - 8))); n -= 8; } acc &= ((uint64_t)1 << n) - 1; } }
    void align() { if (n) put(0, 8 - n); }
};
uint8_t crc8(const uint8_t* p, size_t n) { uint8_t c = 0; for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c & 0x80 ? (uint8_t)(c << 1 ^ 0x07) : (uint8_t)(c << 1); } return c; }
uint16_t crc16(const uint8_t* p, size_t n) { uint16_t c = 0; for (size_t i = 0; i < n; i++) { c ^= (uint16_t)(p[i] << 8); for (int k = 0; k < 8; k++) c = c & 0x8000 ? (uint16_t)(c << 1 ^ 0x8005) : (uint16_t)(c << 1); } return c; }
void putRice(BitW& w, uint32_t u, int k) { uint32_t q = u >> k; while (q >= 32) { w.put(0, 32); q -= 32; } w.put(1, (int)q + 1); if (k) w.put(u & ((1u << k) - 1), k); }
}

static void flacFrame(const int16_t* s, int n, uint64_t frameNo, std::vector<uint8_t>& out) {
    std::vector<uint8_t> f; f.push_back(0xFF); f.push_back(0xF8);
    bool std4096 = n == 4096; f.push_back((uint8_t)((std4096 ? 12 : 7) << 4 | 0)); f.push_back(0x08);       // block size code, sample rate from STREAMINFO / mono, 16 bit
    if (frameNo < 0x80) f.push_back((uint8_t)frameNo);                                                       // frame number, UTF-8 style
    else { int ex = frameNo < 0x800 ? 1 : frameNo < 0x10000 ? 2 : frameNo < 0x200000 ? 3 : 4; static const uint8_t lead[5] = {0, 0xC0, 0xE0, 0xF0, 0xF8}; f.push_back((uint8_t)(lead[ex] | (frameNo >> (6 * ex)))); for (int i = ex - 1; i >= 0; i--) f.push_back((uint8_t)(0x80 | (frameNo >> (6 * i) & 0x3F))); }
    if (!std4096) { f.push_back((uint8_t)((n - 1) >> 8)); f.push_back((uint8_t)(n - 1)); }
    f.push_back(crc8(f.data(), f.size()));
    BitW w; bool constant = true; for (int i = 1; i < n; i++) if (s[i] != s[0]) { constant = false; break; }
    if (constant) { w.put(0x00, 8); w.put((uint16_t)s[0], 16); }
    else {
        int bestOrder = 0; double bestSum = 1e300; std::vector<int32_t> res(n), bestRes;
        for (int o = 0; o <= 4 && o < n; o++) {
            double sum = 0;
            for (int i = o; i < n; i++) {
                int32_t r;
                switch (o) { case 0: r = s[i]; break; case 1: r = s[i] - s[i - 1]; break; case 2: r = s[i] - 2 * s[i - 1] + s[i - 2]; break;
                             case 3: r = s[i] - 3 * s[i - 1] + 3 * s[i - 2] - s[i - 3]; break; default: r = s[i] - 4 * s[i - 1] + 6 * s[i - 2] - 4 * s[i - 3] + s[i - 4]; }
                res[i] = r; sum += std::abs(r);
            }
            if (sum < bestSum) { bestSum = sum; bestOrder = o; bestRes = res; }
        }
        int o = bestOrder; std::vector<uint32_t> u(n, 0); for (int i = o; i < n; i++) u[i] = ((uint32_t)bestRes[i] << 1) ^ (uint32_t)(bestRes[i] >> 31);
        int bestPo = 0, bestBits = 1 << 30; std::vector<int> bestK;
        for (int po = 0; po <= 6; po++) {
            int parts = 1 << po; if (n % parts || (n >> po) <= o) break;
            int bits = 0; std::vector<int> ks;
            for (int pI = 0; pI < parts; pI++) {
                int a = pI == 0 ? o : (n >> po) * pI, b = (n >> po) * (pI + 1); int cnt = b - a; uint64_t sum = 0; for (int i = a; i < b; i++) sum += u[i];
                int k0 = 0; while (k0 < 14 && ((uint64_t)cnt << (k0 + 1)) <= sum) k0++;                  // estimate, then try k0 and k0 + 1
                int bestk = 0; uint64_t bc = ~(uint64_t)0;
                for (int k = k0; k <= std::min(14, k0 + 1); k++) { uint64_t c = (uint64_t)cnt * (k + 1); for (int i = a; i < b; i++) c += u[i] >> k; if (c < bc) { bc = c; bestk = k; } }
                ks.push_back(bestk); bits += 4 + (int)std::min<uint64_t>(bc, 1u << 30);
            }
            if (bits < bestBits) { bestBits = bits; bestPo = po; bestK = ks; }
        }
        if (bestBits + 2 + 4 + o * 16 >= n * 16) { w.put(0x02, 8); for (int i = 0; i < n; i++) w.put((uint16_t)s[i], 16); }   // verbatim
        else {
            w.put((uint64_t)(8 + o) << 1, 8); for (int i = 0; i < o; i++) w.put((uint16_t)s[i], 16);
            w.put(0, 2); w.put(bestPo, 4);
            for (int pI = 0; pI < (1 << bestPo); pI++) { int a = pI == 0 ? o : (n >> bestPo) * pI, b = (n >> bestPo) * (pI + 1); w.put(bestK[pI], 4); for (int i = a; i < b; i++) putRice(w, u[i], bestK[pI]); }
        }
    }
    w.align(); f.insert(f.end(), w.b.begin(), w.b.end()); uint16_t c = crc16(f.data(), f.size()); f.push_back((uint8_t)(c >> 8)); f.push_back((uint8_t)c);
    out.insert(out.end(), f.begin(), f.end());
}

std::vector<uint8_t> encodeFlac(const std::vector<int16_t>& pcm, int rate) {
    std::vector<uint8_t> o = {'f', 'L', 'a', 'C', 0x80, 0, 0, 34}; uint64_t total = pcm.size(); int bs = total && total < 4096 ? std::max<int>((int)total, 16) : 4096;   // STREAMINFO block sizes must be >= 16
    o.push_back((uint8_t)(bs >> 8)); o.push_back((uint8_t)bs); o.push_back((uint8_t)(bs >> 8)); o.push_back((uint8_t)bs);       // min / max block size
    for (int i = 0; i < 6; i++) o.push_back(0);                                                                                 // min / max frame size unknown
    uint64_t v = (uint64_t)rate << 44 | (uint64_t)0 << 41 | (uint64_t)15 << 36 | total; for (int i = 7; i >= 0; i--) o.push_back((uint8_t)(v >> (8 * i)));
    for (int i = 0; i < 16; i++) o.push_back(0);                                                                                // MD5 unknown
    uint64_t fn = 0; for (size_t p = 0; p < pcm.size(); p += 4096, fn++) flacFrame(&pcm[p], (int)std::min<size_t>(4096, pcm.size() - p), fn, o);
    return o;
}

// ---------------------------------------------------------------------------------------------------------- output
static void put32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; i++) o.push_back((uint8_t)(v >> (8 * i))); }

static std::vector<uint8_t> buildStudybox(const std::vector<Page>& pages, uint32_t audioKind, const std::vector<uint8_t>& audio) {
    std::vector<uint8_t> o = {'S', 'T', 'B', 'X'}; put32(o, 4); put32(o, 0x100);
    for (const Page& g : pages) {
        put32(o, 0x45474150u /* "PAGE" */); put32(o, (uint32_t)(8 + g.bytes.size())); put32(o, (uint32_t)std::nearbyint(g.lead)); put32(o, (uint32_t)std::nearbyint(g.data));
        o.insert(o.end(), g.bytes.begin(), g.bytes.end());
    }
    put32(o, 0x49445541u /* "AUDI" */); put32(o, (uint32_t)(4 + audio.size())); put32(o, audioKind); o.insert(o.end(), audio.begin(), audio.end());
    return o;
}

static std::vector<uint8_t> wavBytes(const std::vector<int16_t>& pcm, int rate) {
    std::vector<uint8_t> o = {'R', 'I', 'F', 'F'}; put32(o, (uint32_t)(36 + pcm.size() * 2)); const char* t = "WAVEfmt "; o.insert(o.end(), t, t + 8);
    put32(o, 16); o.push_back(1); o.push_back(0); o.push_back(1); o.push_back(0); put32(o, (uint32_t)rate); put32(o, (uint32_t)rate * 2); o.push_back(2); o.push_back(0); o.push_back(16); o.push_back(0);
    o.insert(o.end(), {'d', 'a', 't', 'a'}); put32(o, (uint32_t)(pcm.size() * 2));
    size_t at = o.size(); o.resize(at + pcm.size() * 2); for (size_t i = 0; i < pcm.size(); i++) { o[at + 2 * i] = (uint8_t)(pcm[i] & 255); o[at + 2 * i + 1] = (uint8_t)((uint16_t)pcm[i] >> 8); }
    return o;
}

bool readWavFloat(const std::vector<uint8_t>& wavData, int& rate, std::vector<std::vector<float>>& channels, std::string& error) {
    Wav w; if (!w.parse(wavData)) { error = w.error; return false; }
    rate = w.rate; channels.assign((size_t)w.ch, std::vector<float>(w.frames));
    for (int c = 0; c < w.ch; c++) for (size_t i = 0; i < w.frames; i++) channels[c][i] = w.at(c, i);
    return true;
}

static std::string fmt(const char* f, ...) { char b[512]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return b; }

bool convert(const std::vector<uint8_t>& wavData, const Options& opt, Result& res, Progress progress) {
    res = Result(); auto prog = [&](double fr, const char* what) { return !progress || progress(fr, what); };
    auto fail = [&](const std::string& e) { res.ok = false; res.error = e; return false; };
    Wav w; if (!w.parse(wavData)) return fail(w.error);
    if (w.frames < 100) return fail("The WAV file is empty.");
    std::string& log = res.report;
    log += fmt("%d Hz, %d channel(s), %d-bit, %.1f s\n", w.rate, w.ch, w.bits, (double)w.frames / w.rate);
    if (w.rate < 32000) log += fmt("WARNING: %d Hz is too low to time 4800 bit/s MFM reliably; record or resample at 44100 Hz or more.\n", w.rate);
    int dch = opt.dataChannel >= 0 ? opt.dataChannel : (w.ch >= 2 ? 1 : 0);
    if (dch >= w.ch) return fail(fmt("The data channel %d does not exist in this file.", dch));
    std::vector<int> cands = {dch}; for (int c = 0; c < w.ch; c++) if (c != dch) cands.push_back(c);
    std::vector<Page> pages; int used = dch; int ci = 0;
    for (int c : cands) {
        std::vector<double> te; double base = std::min(ci, 1) * 0.4; ci++;
        if (!findEdges(w, c, te, [&](double f) { return prog(base + f * 0.4, "Finding transitions on the data channel..."); })) return fail("Cancelled.");
        if (!prog(base + 0.4, "Decoding pages...")) return fail("Cancelled.");
        pages = decode(te, w.rate, opt.leadinBits); used = c;
        log += fmt("data channel %d: %zu transitions, %zu page(s) found\n", c, te.size(), pages.size());
        if (!pages.empty() || opt.dataChannel >= 0) break;
    }
    if (pages.empty()) return fail("No pages found. Is this a Study Box recording? Check that the data is on one channel (right on a real tape), or lower the page split length if the lead-in tone is short.");
    // audio track
    int ach = opt.audioChannel >= 0 ? opt.audioChannel : -1;
    if (ach < 0) for (int c = 0; c < w.ch; c++) if (c != used) { ach = c; break; }
    if (ach >= w.ch) return fail(fmt("The narration channel %d does not exist in this file.", ach));
    if (!prog(0.8, "Preparing the narration...")) return fail("Cancelled.");
    std::vector<int16_t> pcm = ach >= 0 ? w.pcm16(ach) : std::vector<int16_t>(w.frames, 0);
    log += ach >= 0 ? fmt("narration from channel %d\n", ach) : std::string("no narration channel (mono input): the audio track will be silent\n");
    std::vector<uint8_t> audio; uint32_t kind;
    if (opt.flac) { if (!prog(0.85, "Compressing the narration (FLAC)...")) return fail("Cancelled."); audio = encodeFlac(pcm, w.rate); kind = 1; }
    else { audio = wavBytes(pcm, w.rate); kind = 0; }
    long long tot = 0; int bad = 0;
    for (size_t i = 0; i < pages.size(); i++) {
        const Page& g = pages[i]; tot += (long long)g.bytes.size(); if (!g.cut.empty() || g.clockErr) bad++;
        log += fmt("  page %2zu  lead-in %8.2f s (%d bits)  data %8.2f s  %6zu bytes  clock errors %d%s%s%s\n", i + 1, g.lead / w.rate, g.leadBits, g.data / w.rate, g.bytes.size(), g.clockErr,
                   g.cut.empty() ? "" : "  CUT: ", g.cut.c_str(), g.cut.empty() && !g.note.empty() ? ("  (" + g.note + ")").c_str() : "");
    }
    log += fmt("%zu pages, %lld bytes of data; %d page(s) with problems\n", pages.size(), tot, bad);
    res.studybox = buildStudybox(pages, kind, audio); res.pages = (int)pages.size(); res.badPages = bad; res.dataBytes = tot; res.ok = true;
    prog(1.0, "Done.");
    return true;
}

}  // namespace w2s
