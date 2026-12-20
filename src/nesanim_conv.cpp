// GIF + NSF + WAV -> .nesanim. See nesanim_conv.h.
#include "nesanim_conv.h"
#include "nes.h"
#include "wav2studybox.h"
#include "tapeprep.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace nanimconv {
namespace {

// ================================================================ GIF89a decoder ===========================================================
// Composes every frame onto a canvas (disposal methods 0-3, transparency, interlacing, local palettes, sub-rectangles) and hands out the
// whole canvas after each frame. Pixels: 0xFFRRGGBB, or 0 where nothing has been drawn (transparent).

size_t lzwDecode(const uint8_t* in, size_t inN, int minCode, uint8_t* out, size_t total) {
    if (minCode < 1 || minCode > 11) return 0;
    static thread_local uint16_t prefix[4096]; static thread_local uint8_t suffix[4096], stack[4100];
    const int clear = 1 << minCode, eoi = clear + 1; int size = minCode + 1, next = eoi + 1, prev = -1, first = 0;
    uint32_t bits = 0; int nb = 0; size_t ip = 0, op = 0; bool stop = false;
    while (op < total && !stop) {
        while (nb < size && ip < inN) { bits |= (uint32_t)in[ip++] << nb; nb += 8; }
        if (nb < size) break;
        int code = (int)(bits & ((1u << size) - 1)); bits >>= size; nb -= size;
        if (code == clear) { size = minCode + 1; next = eoi + 1; prev = -1; continue; }
        if (code == eoi) break;
        if (prev < 0) { if (code >= clear) break; out[op++] = (uint8_t)code; prev = code; first = code; continue; }
        int cur = code, sp = 0;
        if (code >= next) { if (code > next) break; stack[sp++] = (uint8_t)first; cur = prev; }
        while (cur >= clear) { if (sp >= 4096 || cur > 4095) { stop = true; break; } stack[sp++] = suffix[cur]; cur = prefix[cur]; }
        if (stop) break;
        first = cur; stack[sp++] = (uint8_t)cur;
        while (sp && op < total) out[op++] = stack[--sp];
        if (next < 4096) { prefix[next] = (uint16_t)prev; suffix[next] = (uint8_t)first; next++; if (next == (1 << size) && size < 12) size++; }
        prev = code;
    }
    return op;
}

struct GifReader {
    const uint8_t* d = nullptr; size_t n = 0, pos = 0;
    int sw = 0, sh = 0, loops = -1; std::vector<uint32_t> gct;
    std::vector<uint32_t> canvas, saved; int prevDisp = 0, px = 0, py = 0, pw = 0, ph = 0;
    int gceDisp = 0, gceTrans = -1, gceDelay = 0; bool shortData = false;

    bool open(const uint8_t* data, size_t size, std::string& err) {
        d = data; n = size;
        if (n < 13 || memcmp(d, "GIF8", 4) != 0 || (d[4] != '7' && d[4] != '9') || d[5] != 'a') { err = "That is not a GIF file."; return false; }
        sw = d[6] | d[7] << 8; sh = d[8] | d[9] << 8; int fl = d[10]; pos = 13;
        if (sw < 1 || sh < 1 || (uint64_t)sw * sh > 64ull * 1024 * 1024) { err = "The GIF has an unreasonable size."; return false; }
        if (fl & 0x80) { size_t cnt = (size_t)2 << (fl & 7); if (pos + cnt * 3 > n) { err = "The GIF is truncated."; return false; } gct.resize(cnt); for (size_t i = 0; i < cnt; i++) gct[i] = 0xFF000000u | d[pos + i * 3] << 16 | d[pos + i * 3 + 1] << 8 | d[pos + i * 3 + 2]; pos += cnt * 3; }
        canvas.assign((size_t)sw * sh, 0); return true;
    }
    void skipBlocks() { while (pos < n) { int l = d[pos++]; if (!l) break; pos += (size_t)l; } if (pos > n) pos = n; }
    // 1 = a frame was produced, 0 = the end, -1 = error
    int next(std::vector<uint32_t>& out, int& delayCs, std::string& err) {
        while (true) {
            if (pos >= n) return 0;
            int b = d[pos++];
            if (b == 0x3B) return 0;
            if (b == 0x21) {
                if (pos >= n) return 0;
                int label = d[pos++];
                if (label == 0xF9) {
                    if (pos + 5 <= n && d[pos] >= 4) { int fl = d[pos + 1]; gceDisp = (fl >> 2) & 7; gceTrans = (fl & 1) ? d[pos + 4] : -1; gceDelay = d[pos + 2] | d[pos + 3] << 8; }
                    skipBlocks();
                } else if (label == 0xFF && pos + 12 <= n && d[pos] == 11 && !memcmp(d + pos + 1, "NETSCAPE2.0", 11)) {
                    pos += 12;
                    while (pos < n) { int l = d[pos++]; if (!l) break; if (l >= 3 && pos + 3 <= n && d[pos] == 1) loops = d[pos + 1] | d[pos + 2] << 8; pos += (size_t)l; }
                    if (pos > n) pos = n;
                } else skipBlocks();
                continue;
            }
            if (b != 0x2C) { err = "The GIF contains unexpected data (it may be damaged)."; return -1; }
            if (pos + 9 > n) { err = "The GIF is truncated."; return -1; }
            int ix = d[pos] | d[pos + 1] << 8, iy = d[pos + 2] | d[pos + 3] << 8, iw = d[pos + 4] | d[pos + 5] << 8, ih = d[pos + 6] | d[pos + 7] << 8, fl = d[pos + 8]; pos += 9;
            if ((uint64_t)iw * ih > 64ull * 1024 * 1024) { err = "A GIF frame has an unreasonable size."; return -1; }
            std::vector<uint32_t> lct; const std::vector<uint32_t>* tab = &gct;
            if (fl & 0x80) { size_t cnt = (size_t)2 << (fl & 7); if (pos + cnt * 3 > n) { err = "The GIF is truncated."; return -1; } lct.resize(cnt); for (size_t i = 0; i < cnt; i++) lct[i] = 0xFF000000u | d[pos + i * 3] << 16 | d[pos + i * 3 + 1] << 8 | d[pos + i * 3 + 2]; pos += cnt * 3; tab = &lct; }
            if (pos >= n) { err = "The GIF is truncated."; return -1; }
            int minCode = d[pos++]; std::vector<uint8_t> data;
            while (pos < n) { size_t l = d[pos++]; if (!l) break; if (pos + l > n) l = n - pos; data.insert(data.end(), d + pos, d + pos + l); pos += l; }
            std::vector<uint8_t> idx((size_t)iw * ih, 0); size_t got = lzwDecode(data.data(), data.size(), minCode, idx.data(), idx.size()); if (got < idx.size()) shortData = true;
            // dispose of the previous frame, then draw this one
            if (prevDisp == 2) { for (int y = py; y < py + ph && y < sh; y++) for (int x = px; x < px + pw && x < sw; x++) if (y >= 0 && x >= 0) canvas[(size_t)y * sw + x] = 0; }
            else if (prevDisp == 3 && saved.size() == canvas.size()) canvas = saved;
            if (gceDisp == 3) saved = canvas;
            std::vector<int> order(ih); if (fl & 0x40) { int r = 0; static const int ST[4] = {0, 4, 2, 1}, SP[4] = {8, 8, 4, 2}; for (int ps = 0; ps < 4; ps++) for (int y = ST[ps]; y < ih; y += SP[ps]) order[r++] = y; } else for (int y = 0; y < ih; y++) order[y] = y;
            for (int r = 0; r < ih; r++) {
                int cy = iy + order[r]; if (cy < 0 || cy >= sh) continue;
                for (int x = 0; x < iw; x++) {
                    int cx = ix + x; if (cx < 0 || cx >= sw) continue; int v = idx[(size_t)r * iw + x]; if (v == gceTrans) continue;
                    canvas[(size_t)cy * sw + cx] = (size_t)v < tab->size() ? (*tab)[v] : 0xFF000000u;
                }
            }
            out = canvas; delayCs = gceDelay; prevDisp = gceDisp; px = ix; py = iy; pw = iw; ph = ih; gceDisp = 0; gceTrans = -1; gceDelay = 0;
            return 1;
        }
    }
};

// A decoded canvas -> 256x240 opaque colours (0xFFRRGGBB); transparent pixels become black.
void fitFrame(const std::vector<uint32_t>& src, int sw, int sh, int mode, std::vector<uint32_t>& dst) {
    const int W = nanim::W, H = nanim::H; dst.assign((size_t)W * H, 0xFF000000u);
    auto px = [&](int x, int y) { uint32_t c = src[(size_t)y * sw + x]; return c ? c : 0xFF000000u; };
    if (sw == W && sh == H) { for (size_t i = 0; i < dst.size(); i++) dst[i] = src[i] ? src[i] : 0xFF000000u; return; }
    if (mode == FIT_CENTER) { int ox = (W - sw) / 2, oy = (H - sh) / 2; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int sx = x - ox, sy = y - oy; if (sx >= 0 && sx < sw && sy >= 0 && sy < sh) dst[(size_t)y * W + x] = px(sx, sy); } return; }
    int dw = W, dh = H, ox = 0, oy = 0;
    if (mode == FIT_FIT) { double s = std::min((double)W / sw, (double)H / sh); dw = std::max(1, std::min(W, (int)std::lround(sw * s))); dh = std::max(1, std::min(H, (int)std::lround(sh * s))); ox = (W - dw) / 2; oy = (H - dh) / 2; }
    for (int y = 0; y < dh; y++) { int sy = std::min(sh - 1, (int)((int64_t)y * sh / dh)); for (int x = 0; x < dw; x++) { int sx = std::min(sw - 1, (int)((int64_t)x * sw / dw)); dst[(size_t)(y + oy) * W + x + ox] = px(sx, sy); } }
}

// Runs the decoder over the whole GIF. cb(frame256x240, delayCs) once per frame; returns false (with err) on failure or cancellation.
struct GifInfo { int sw = 0, sh = 0, frames = 0, loops = -1; bool shortData = false; };
bool scanGif(const std::vector<uint8_t>& gif, int fit, GifInfo& info, std::string& err, const Progress& prog, double p0, double p1, const char* what,
             const std::function<void(const std::vector<uint32_t>&, int)>& cb) {
    GifReader g; if (!g.open(gif.data(), gif.size(), err)) return false;
    info.sw = g.sw; info.sh = g.sh;
    if ((g.sw != nanim::W || g.sh != nanim::H) && fit == FIT_REJECT) { err = "The GIF is " + std::to_string(g.sw) + "x" + std::to_string(g.sh) + ", not 256x240. Resize it, or choose how it should be fitted."; return false; }
    std::vector<uint32_t> cv, out; int delay = 0, frames = 0;
    while (true) {
        int r = g.next(cv, delay, err); if (r < 0) return false; if (r == 0) break;
        fitFrame(cv, g.sw, g.sh, fit, out); cb(out, delay); frames++;
        if (frames > 100000) { err = "The GIF has more than 100000 frames."; return false; }
        if (prog && (frames & 7) == 0 && !prog(p0 + (p1 - p0) * std::min(0.95, (double)g.pos / (double)g.n), what)) { err = "Cancelled."; return false; }
    }
    if (frames == 0) { err = "The GIF contains no frames."; return false; }
    info.frames = frames; info.loops = g.loops; info.shortData = g.shortData; return true;
}

// ================================================================ palettes ===================================================================
// NES colours that are never chosen: the "blacker than black" duplicates. $0F stays as the one black.
bool excluded(int i) { static const int E[] = {0x0D, 0x0E, 0x1D, 0x1E, 0x1F, 0x2E, 0x2F, 0x3E, 0x3F}; for (int e : E) if (e == i) return true; return false; }
const std::vector<int>& prefOrder() {            // the order in which a palette is searched: $0F and $30 first, so black and white resolve to them
    static std::vector<int> o; if (o.empty()) { o.push_back(0x0F); o.push_back(0x30); for (int i = 0; i < 64; i++) if (!excluded(i) && i != 0x30) o.push_back(i); } return o;
}
inline int dist(uint32_t a, uint32_t b) {        // "redmean" colour distance (squared, scaled), good enough to tell a palette from its neighbours
    int r1 = a >> 16 & 255, g1 = a >> 8 & 255, b1 = a & 255, r2 = b >> 16 & 255, g2 = b >> 8 & 255, b2 = b & 255, rm = (r1 + r2) / 2, dr = r1 - r2, dg = g1 - g2, db = b1 - b2;
    return (((512 + rm) * dr * dr) >> 8) + 4 * dg * dg + (((767 - rm) * db * db) >> 8);
}
int nearest(uint32_t rgb, const uint32_t* pal, int* d2 = nullptr) {
    int best = -1, bd = 0x7FFFFFFF; for (int i : prefOrder()) { int d = dist(rgb, pal[i]); if (d < bd) { bd = d; best = i; if (!d) break; } }
    if (d2) *d2 = bd;
    return best;
}

}  // namespace

std::vector<PaletteCand> standardCandidates(const uint32_t* current, const char* currentId, int tint, int hue) {
    std::vector<PaletteCand> v;
    if (current) { PaletteCand c; c.id = currentId && *currentId ? currentId : "current"; c.name = "the palette selected in the emulator"; memcpy(c.rgb, current, sizeof c.rgb); v.push_back(c); }
    auto add = [&](const char* id, const char* name) { PaletteCand c; c.id = id; c.name = name; if (nes::palPresetRGB(id, tint, hue, c.rgb)) v.push_back(c); };
    add("orig", "FlipNES original");   // ("ntsc", the generated palette, is one of the presets)
    for (size_t i = 0; i < nes::palPresetCount(); i++) { const char *grp, *id, *name; nes::palPresetInfo(i, &grp, &id, &name); add(id, (std::string(grp) + ": " + name).c_str()); }
    return v;
}

namespace {

typedef std::vector<std::pair<uint32_t, uint64_t>> Hist;

bool collectHistogram(const std::vector<uint8_t>& gif, int fit, Hist& h, GifInfo& gi, std::string& err, const Progress& prog, double p0, double p1) {
    std::unordered_map<uint32_t, uint64_t> m; m.reserve(1024);
    bool ok = scanGif(gif, fit, gi, err, prog, p0, p1, "Looking at the colours...", [&](const std::vector<uint32_t>& f, int) {
        uint32_t last = f[0]; uint64_t run = 0;
        for (uint32_t c : f) { if (c == last) { run++; continue; } m[last] += run; last = c; run = 1; }
        m[last] += run;
    });
    if (!ok) return false;
    h.assign(m.begin(), m.end()); std::sort(h.begin(), h.end()); return true;
}

void rank(const Hist& h, const std::vector<PaletteCand>& cands, std::vector<PaletteScore>& out) {
    out.clear(); double tot = 0; for (auto& e : h) tot += (double)e.second; if (tot <= 0) tot = 1;
    for (auto& c : cands) {
        double err = 0, ex = 0;
        for (auto& e : h) { int d2; nearest(e.first, c.rgb, &d2); err += (double)e.second * std::sqrt((double)d2 / 4.0); if (!d2) ex += (double)e.second; }
        PaletteScore s; s.id = c.id; s.name = c.name; s.meanErr = err / tot; s.exactPct = 100.0 * ex / tot; out.push_back(s);
    }
    std::vector<size_t> ord(out.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
    std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { if (std::fabs(out[a].meanErr - out[b].meanErr) > 1e-9) return out[a].meanErr < out[b].meanErr; return out[a].exactPct > out[b].exactPct; });
    std::vector<PaletteScore> s2; for (size_t i : ord) s2.push_back(out[i]); out.swap(s2);
}

std::string summarise(const Detection& d) {
    char b[320]; std::string o;
    snprintf(b, sizeof b, "GIF: %dx%d, %d frame%s, %ld distinct colour%s\n", d.width, d.height, d.frames, d.frames == 1 ? "" : "s", d.distinctColors, d.distinctColors == 1 ? "" : "s"); o += b;
    for (size_t i = 0; i < d.ranking.size() && i < 4; i++) {
        const PaletteScore& s = d.ranking[i];
        snprintf(b, sizeof b, "%s %s [%s]: %.0f%% of the pixels match exactly, average error %.1f\n", i == 0 ? "Best match:" : "           ", s.name.c_str(), s.id.c_str(), s.exactPct, s.meanErr); o += b;
    }
    if (!d.ranking.empty()) {
        const PaletteScore& s = d.ranking[0];
        if (s.exactPct >= 99.99) o += "The picture uses only colours of this palette.\n";
        else if (s.exactPct >= 80) o += "Most colours belong to this palette; the rest will be snapped to the nearest NES colour.\n";
        else o += "This picture does not look like it was drawn with a NES palette; every colour will be snapped to the nearest NES colour.\n";
    }
    return o;
}

}  // namespace

bool detectPalette(const std::vector<uint8_t>& gif, const std::vector<PaletteCand>& cands0, Detection& out, Progress progress) {
    out = Detection(); std::vector<PaletteCand> cands = cands0.empty() ? standardCandidates() : cands0;
    Hist h; GifInfo gi; std::string err;
    if (!collectHistogram(gif, FIT_FIT, h, gi, err, progress, 0, 1)) { out.error = err; return false; }
    out.width = gi.sw; out.height = gi.sh; out.frames = gi.frames; out.gifLoops = gi.loops; out.distinctColors = (long)h.size(); out.needsFit = gi.sw != nanim::W || gi.sh != nanim::H;
    rank(h, cands, out.ranking); out.summary = summarise(out); out.ok = true; return true;
}

// ================================================================ audio =======================================================================
namespace {
bool preparePcm(const std::vector<uint8_t>& wav, const Options& opt, nanim::BuildIn& bi, std::string& report, std::string& err) {
    int rate = 0; std::vector<std::vector<float>> ch; if (!w2s::readWavFloat(wav, rate, ch, err)) return false;
    if (ch.empty() || ch[0].empty()) { err = "The .wav file contains no audio."; return false; }
    size_t n = ch[0].size(); for (auto& c : ch) n = std::min(n, c.size());
    std::vector<float> x(n, 0.f); for (auto& c : ch) for (size_t i = 0; i < n; i++) x[i] += c[i]; for (auto& v : x) v /= (float)ch.size();
    std::vector<std::vector<float>>().swap(ch);
    if (opt.pcmRate >= 4000 && opt.pcmRate < rate) { x = tp::resample(x, rate, opt.pcmRate); rate = opt.pcmRate; }
    if (opt.normalize) { float pk = 0; for (float v : x) pk = std::max(pk, std::fabs(v)); if (pk > 1e-6f) { float g = 0.95f / pk; for (auto& v : x) v *= g; } }
    std::vector<int16_t> pcm(x.size()); for (size_t i = 0; i < x.size(); i++) { double v = std::floor(x[i] * 32768.0 + 0.5); pcm[i] = (int16_t)std::max(-32768.0, std::min(32767.0, v)); }
    if (pcm.size() > 0x7FFFFFFFu / 2) { err = "The .wav file is too long."; return false; }
    bi.hasPcm = true; bi.pcmRate = (uint32_t)rate; bi.pcmCount = (uint32_t)pcm.size(); bi.pcmKind = 0;
    bi.pcmData.resize(pcm.size() * 2); for (size_t i = 0; i < pcm.size(); i++) { bi.pcmData[2 * i] = (uint8_t)pcm[i]; bi.pcmData[2 * i + 1] = (uint8_t)((uint16_t)pcm[i] >> 8); }
    char b[200]; snprintf(b, sizeof b, "PCM audio: %d Hz mono, %.1f s", rate, (double)pcm.size() / rate);
    if (opt.flac) { std::vector<uint8_t> fl = w2s::encodeFlac(pcm, rate); if (!fl.empty() && fl.size() < bi.pcmData.size()) { snprintf(b + strlen(b), sizeof b - strlen(b), ", FLAC %zu KB (raw would be %zu KB)", fl.size() / 1024, bi.pcmData.size() / 1024); bi.pcmData.swap(fl); bi.pcmKind = 1; } }
    report += std::string(b) + "\n"; return true;
}
}  // namespace

// ================================================================ conversion ===================================================================
bool convert(const std::vector<uint8_t>& gif, const Options& opt, Result& res, Progress progress) {
    res = Result(); std::string err; auto fail = [&](const std::string& e) { res.ok = false; res.error = e; return false; };
    auto prog = [&](double f, const char* w) { return !progress || progress(f, w); };
    std::vector<PaletteCand> cands = opt.candidates.empty() ? standardCandidates() : opt.candidates;
    // audio first: these are quick and their errors are the most likely
    nanim::BuildIn bi; std::string rep, warn; nanim::NsfInfo ni; int region = opt.region;
    if (!opt.nsf.empty()) {
        if (!nanim::nsfParse(opt.nsf.data(), opt.nsf.size(), ni, err)) return fail("NSF: " + err);
        int song = opt.nsfSong <= 0 ? ni.start : opt.nsfSong; if (song > ni.songs) return fail("The NSF has only " + std::to_string(ni.songs) + " song(s); song " + std::to_string(song) + " does not exist.");
        bi.nsf = opt.nsf; bi.nsfSong = song; if (region < 0) region = ni.pal() ? 1 : 0;
        char b[300]; snprintf(b, sizeof b, "NSF: \"%s\" by %s, song %d of %d%s%s\n", ni.title.c_str(), ni.artist.c_str(), song, ni.songs, ni.banked ? ", bank switched" : "", ni.pal() ? ", PAL tune" : ""); rep += b;
        std::string ex = nanim::nsfExpansionNames(ni.expansion); if (!ex.empty()) warn += "This NSF uses expansion audio (" + ex + "); only the standard NES sound channels will be played.\n";
    }
    if (!opt.wav.empty() && !preparePcm(opt.wav, opt, bi, rep, err)) return fail("WAV: " + err);
    if (!prog(0.02, "Looking at the colours...")) return fail("Cancelled.");

    // pass 1: the palette
    Hist h; GifInfo gi; if (!collectHistogram(gif, opt.fit, h, gi, err, progress, 0.02, 0.35)) return fail(err);
    Detection& det = res.detection; det.width = gi.sw; det.height = gi.sh; det.frames = gi.frames; det.gifLoops = gi.loops; det.distinctColors = (long)h.size(); det.needsFit = gi.sw != nanim::W || gi.sh != nanim::H;
    rank(h, cands, det.ranking); det.summary = summarise(det); det.ok = true;
    int ci = 0;
    if (!opt.paletteId.empty() && opt.paletteId != "auto") { ci = -1; for (size_t i = 0; i < cands.size(); i++) if (cands[i].id == opt.paletteId) { ci = (int)i; break; } if (ci < 0) return fail("There is no palette called \"" + opt.paletteId + "\"."); }
    else { for (size_t i = 0; i < cands.size(); i++) if (cands[i].id == det.ranking[0].id) { ci = (int)i; break; } }
    const PaletteCand& pal = cands[ci];

    // pass 2: quantise and compress
    std::unordered_map<uint32_t, uint8_t> cache; std::vector<uint8_t> idx(nanim::PIXELS); nanim::VideoEncoder enc(opt.keyInterval); uint64_t exact = 0, total = 0;
    if (!scanGif(gif, opt.fit, gi, err, progress, 0.35, 0.95, "Converting the frames...", [&](const std::vector<uint32_t>& f, int cs) {
        for (int i = 0; i < nanim::PIXELS; i++) {
            auto it = cache.find(f[i]); uint8_t v;
            if (it == cache.end()) { int d2; v = (uint8_t)nearest(f[i], pal.rgb, &d2); cache[f[i]] = v; if (d2 == 0) cache[f[i]] |= 0x80; it = cache.find(f[i]); }
            v = it->second; exact += v >> 7; idx[i] = v & 63;
        }
        total += nanim::PIXELS;
        int ms = cs <= (opt.fixDelays ? 1 : 0) ? (opt.fixDelays ? 100 : 10) : cs * 10; enc.add(idx.data(), ms);
    })) return fail(err);
    if (gi.shortData) warn += "Some GIF frames were incomplete (damaged data); the missing pixels are shown as the first palette colour.\n";
    if (det.needsFit) warn += std::string("The GIF is ") + std::to_string(gi.sw) + "x" + std::to_string(gi.sh) + "; it was " + (opt.fit == FIT_STRETCH ? "stretched" : opt.fit == FIT_CENTER ? "centered (cropped or padded)" : "scaled to fit") + " into 256x240.\n";

    bi.region = region < 0 ? 0 : region; bi.video = &enc;
    bi.loopCount = opt.loopCount < 0 ? (gi.loops < 0 ? 1 : gi.loops) : opt.loopCount; bi.loopMode = (bi.nsf.empty() && !bi.hasPcm) ? nanim::LOOP_AUDIO_ONCE : opt.loopMode;
    bi.title = opt.title.empty() && !bi.nsf.empty() ? ni.title : opt.title; bi.meta = opt.meta;
    bi.palId = pal.id; bi.palMatch = total ? (int)(100.0 * (double)exact / (double)total + 0.5) : 0; if (opt.embedPalette) { bi.hasPal = true; for (int i = 0; i < 64; i++) bi.pal[i] = pal.rgb[i]; }
    if (!bi.hasPcm && bi.nsf.empty()) warn += "No audio was added: the animation will be silent.\n";
    if (!prog(0.97, "Writing the file...")) return fail("Cancelled.");
    if (!nanim::build(bi, res.file, err)) return fail(err);

    res.ok = true; res.frames = (int)enc.frames(); res.seconds = (double)enc.totalMs() / 1000.0; res.paletteId = pal.id; res.palMatch = bi.palMatch;
    char b[300]; std::string r = det.summary;
    snprintf(b, sizeof b, "\nUsing palette: %s [%s]\n", pal.name.c_str(), pal.id.c_str()); r += b;
    snprintf(b, sizeof b, "%d frames, %.2f s per loop, %s; %d%% of the pixels were exact palette colours\n", res.frames, res.seconds, bi.loopCount == 0 ? "loops forever" : (std::to_string(bi.loopCount) + " play(s)").c_str(), res.palMatch); r += b;
    r += rep; snprintf(b, sizeof b, "Output: %zu KB\n", (res.file.size() + 1023) / 1024); r += b;
    if (!warn.empty()) r += "\nWarnings:\n" + warn;
    res.report = r; prog(1.0, "Done"); return true;
}

}  // namespace nanimconv
