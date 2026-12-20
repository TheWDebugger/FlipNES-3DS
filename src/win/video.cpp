#include "video.h"
#include <algorithm>
#include <cmath>
#include <cstring>

FlipSettings FN;
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
void FlipSettings::clean() { bri = clampi(bri, -100, 100); con = clampi(con, -100, 100); col = clampi(col, 0, 160); hue = clampi(hue, -180, 180); str = clampi(str, 0, 100); pat = clampi(pat, 0, 3); }

const FilterDef FILTERS[] = {
    {"none", "None", 0, -1, false}, {"flip", "Flipnote (dithered)", 1, -1, false}, {"flipSolid", "Flipnote (solid)", 2, -1, false}, {"flip3d", "Flipnote 3D", 3, -1, false},
    {"scan", "CRT scanlines", 0, 1, false}, {"grille", "CRT aperture grille", 0, 2, false}, {"crt", "CRT composite (colour bleed + scanlines)", 8, 1, false},
    {"ntsc", "NTSC colour bleed", 8, -1, false}, {"lcd", "LCD grid", 0, 3, false}, {"gb", "Game Boy", 7, 4, false}, {"vb", "Virtual Boy", 6, -1, false},
    {"grey", "Greyscale", 4, -1, false}, {"sepia", "Sepia", 5, -1, false}, {"soft", "Soft (sharp bilinear)", 0, -1, true, 0},
    {"capture", "Capture card (4:3 with side bars)", 0, -1, false, 1}, {"captureRF", "Capture card + NES NTSC composite (RF look)", 0, -1, false, 2},
};
int filterCount() { return (int)(sizeof FILTERS / sizeof FILTERS[0]); }
int filterIndex(const char* id) { for (int i = 0; i < filterCount(); i++) if (!strcmp(FILTERS[i].id, id)) return i; return 0; }

static std::vector<int> bayerM(int n) {
    std::vector<int> m = {0}; static const int T[4] = {0, 2, 3, 1};
    for (int q = 1; q < n; q *= 2) { int w = q * 2; std::vector<int> N(w * w); for (int y = 0; y < w; y++) for (int x = 0; x < w; x++) N[y * w + x] = m[(y % q) * q + x % q] * 4 + T[(y >= q ? 2 : 0) + (x >= q ? 1 : 0)]; m = N; }
    return m;
}
static uint32_t abgr(uint32_t rgb) { return 0xFF000000u | (rgb & 255) << 16 | (rgb >> 8 & 255) << 8 | (rgb >> 16 & 255); }
static void flipnote(const uint32_t* a, uint32_t* o, bool dither, bool v3) {
    FN.clean();
    const uint32_t K = abgr(FN.k), P = abgr(FN.paper), IR = abgr(FN.r), IB = abgr(FN.b), IG = abgr(FN.g), IY = abgr(FN.y);
    double cf = std::pow(2.0, FN.con / 50.0), bo = FN.bri / 200.0; int thr = FN.col, hs = FN.hue;
    std::vector<int> m; int n; if (FN.pat == 0) { n = 2; m = bayerM(2); } else if (FN.pat == 2) { n = 8; m = bayerM(8); } else if (FN.pat == 3) { n = 2; m = {0, 3, 3, 0}; } else { n = 4; m = bayerM(4); }
    int nn = n * n; double str = FN.str / 100.0; std::vector<float> tt(nn); for (int i = 0; i < nn; i++) tt[i] = (float)(.5 + ((m[i] + .5) / nn - .5) * str);
    for (int y = 0; y < 240; y++) for (int x = 0; x < 256; x++) {
        int i = y * 256 + x; uint32_t p = a[i]; int r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255, mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
        double ink = std::min(1.0, (1 - (.299 * r + .587 * g + .114 * b) / 255) * 1.1); uint32_t c = K;
        if (d > thr) {
            double h = (mx == r ? std::fmod((double)(g - b) / d + 6, 6) : mx == g ? (double)(b - r) / d + 2 : (double)(r - g) / d + 4) * 60 + hs; h = std::fmod(std::fmod(h, 360) + 360, 360);
            if (v3) { c = (h >= 300 || h < 28) ? IR : h < 75 ? IY : h < 165 ? IG : IB; ink = std::max(ink, (double)d / mx * .8); }
            else c = (h < 90 || h >= 282) ? IR : IB;
        }
        ink = (ink - .5) * cf + .5 - bo;
        o[i] = ink > (dither ? tt[(y & (n - 1)) * n + (x & (n - 1))] : .5) ? c : P;
    }
}
static double lum(int r, int g, int b) { return .299 * r + .587 * g + .114 * b; }
static void ntscBlur(const uint32_t* a, uint32_t* o) {
    auto cl = [](double v) { return v < 0 ? 0u : v > 255 ? 255u : (uint32_t)v; };
    float nY[256], nI[256], nQ[256], pI[257], pQ[257];
    for (int y = 0; y < 240; y++) {
        int r0 = y * 256; pI[0] = pQ[0] = 0;
        for (int x = 0; x < 256; x++) { uint32_t p = a[r0 + x]; int r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255; nY[x] = (float)(.299 * r + .587 * g + .114 * b); nI[x] = (float)(.596 * r - .274 * g - .322 * b); nQ[x] = (float)(.211 * r - .523 * g + .312 * b); pI[x + 1] = pI[x] + nI[x]; pQ[x + 1] = pQ[x] + nQ[x]; }
        for (int x = 0; x < 256; x++) {
            int l = x > 0 ? x - 1 : 0, h = x < 255 ? x + 1 : 255; double Y = nY[l] * .25 + nY[x] * .5 + nY[h] * .25; int lo = x > 3 ? x - 3 : 0, hi = x < 252 ? x + 3 : 255, n = hi - lo + 1; double I = (pI[hi + 1] - pI[lo]) / n, Q = (pQ[hi + 1] - pQ[lo]) / n;
            o[r0 + x] = 0xFF000000u | cl(Y - 1.106 * I + 1.703 * Q) << 16 | cl(Y - .272 * I - .647 * Q) << 8 | cl(Y + .956 * I + .621 * Q);
        }
    }
}
static void stage1(int kind, const uint32_t* a, uint32_t* o) {
    static const uint32_t GBC[4] = {0xFF0F380F, 0xFF306230, 0xFF0FAC8B, 0xFF0FBC9B};
    switch (kind) {
        case 1: flipnote(a, o, true, false); break;
        case 2: flipnote(a, o, false, false); break;
        case 3: flipnote(a, o, FN.d3, true); break;
        case 4: for (int i = 0; i < 61440; i++) { uint32_t p = a[i]; uint32_t v = (uint32_t)lum(p & 255, p >> 8 & 255, p >> 16 & 255); o[i] = 0xFF000000u | v << 16 | v << 8 | v; } break;
        case 5: for (int i = 0; i < 61440; i++) { uint32_t p = a[i]; double r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255, R = std::min(255.0, .393 * r + .769 * g + .189 * b), G = std::min(255.0, .349 * r + .686 * g + .168 * b), B = std::min(255.0, .272 * r + .534 * g + .131 * b); o[i] = 0xFF000000u | (uint32_t)B << 16 | (uint32_t)G << 8 | (uint32_t)R; } break;
        case 6: for (int i = 0; i < 61440; i++) { uint32_t p = a[i]; double L = lum(p & 255, p >> 8 & 255, p >> 16 & 255) / 255; uint32_t v = (uint32_t)std::min(255.0, std::pow(L, .8) * 255 * 1.1); o[i] = 0xFF000000u | v; } break;
        case 7: for (int i = 0; i < 61440; i++) { uint32_t p = a[i]; double L = lum(p & 255, p >> 8 & 255, p >> 16 & 255) / 255; o[i] = GBC[L < .2 ? 0 : L < .45 ? 1 : L < .72 ? 2 : 3]; } break;
        case 8: ntscBlur(a, o); break;
        default: memcpy(o, a, 61440 * 4);
    }
}
void videoStage1(const uint32_t* fb, int filter, std::vector<uint32_t>& out) { out.resize(61440); stage1(FILTERS[filter].stage1, fb, out.data()); }

static const float* maskOf(int mode) {
    static float near_[27], scan[27], grille[27], lcd[27], lcdGb[27]; static bool init = false;
    if (!init) {
        init = true; for (int i = 0; i < 27; i++) near_[i] = 1;
        const float sm[3] = {.8f, 1.15f, .8f}; for (int dy = 0; dy < 3; dy++) for (int i = 0; i < 9; i++) scan[dy * 9 + i] = sm[dy];
        const float gm[3] = {.85f, 1.1f, .85f}; const float gc[3][3] = {{1.7f, .5f, .5f}, {.5f, 1.7f, .5f}, {.5f, .5f, 1.7f}};
        for (int dy = 0; dy < 3; dy++) for (int dx = 0; dx < 3; dx++) for (int c = 0; c < 3; c++) grille[(dy * 3 + dx) * 3 + c] = gc[dx][c] * gm[dy];
        for (int dy = 0; dy < 3; dy++) for (int dx = 0; dx < 3; dx++) for (int c = 0; c < 3; c++) { float v = (dy == 2 || dx == 2) ? .45f : 1; lcd[(dy * 3 + dx) * 3 + c] = v; v = (dy == 2 || dx == 2) ? .8f : 1; lcdGb[(dy * 3 + dx) * 3 + c] = v; }
    }
    switch (mode) { case 0: return near_; case 1: return scan; case 2: return grille; case 3: return lcd; default: return lcdGb; }
}
static inline uint32_t swapRB(uint32_t c) { return (c & 0xFF00FF00u) | (c & 255) << 16 | (c >> 16 & 255); }

// ================================================================================================================================================
// Capture-card filters. Geometry, blur widths and sharpening were measured from a real NES -> capture card recording of Super Mario Bros.
// (852x480, 4:3 picture with 106 px black bars on each side) by fitting this very pipeline to the footage; the colours of that capture matched the
// "hw" palette, so the plain variant keeps whatever palette is selected. The second variant puts an NES NTSC composite encode/decode in front, driven by
// the raw PPU palette indices like Blargg's nes_ntsc: artifact colours, colour fringing and dot crawl.
// ================================================================================================================================================
namespace {
const double CAP_PI = 3.14159265358979323846;
const int CW = 852, CH = 480, CPX0 = 106, CPW = 640;          // frame, picture start column, picture width
#ifndef CAP_X0
#define CAP_X0 136.82      // column of the NES picture's left edge, in capture pixels (measured; pixel-centre convention)
#endif
#ifndef CAP_Y0
#define CAP_Y0 -5.0
#endif
const double CSX = 590.0 / 256.0, CX0 = CAP_X0, CY0 = CAP_Y0;    // capture pixels per NES pixel, column / row of the NES picture's top-left corner
struct CapPrm { double sy, sc, sv, svc, sharp, sharpr; };       // luma / chroma horizontal sigma, luma / chroma vertical sigma (capture pixels), unsharp amount and radius
const CapPrm CAP_RGB = {0.84, 1.82, 0.55, 1.30, 0.29, 2.41};    // fitted to the footage
const CapPrm CAP_NTSC = {0.50, 0.90, 0.55, 1.30, 0.20, 2.00};   // lighter: the composite stage already supplies the horizontal softness

struct Kern { std::vector<float> k; int r = 0; };
Kern gaussK(double s) { Kern g; g.r = std::max(1, (int)std::ceil(s * 3)); g.k.resize(2 * g.r + 1); double sum = 0; for (int i = -g.r; i <= g.r; i++) { double v = std::exp(-(double)i * i / (2 * s * s)); g.k[i + g.r] = (float)v; sum += v; } for (auto& v : g.k) v = (float)(v / sum); return g; }
void blurRows(const float* src, float* dst, int w, int h, double s) {        // horizontal, edge-clamped; tap-by-tap so the inner loops vectorise
    if (s < .05) { std::copy(src, src + (size_t)w * h, dst); return; }
    Kern g = gaussK(s);
    for (int y = 0; y < h; y++) {
        const float* a = src + (size_t)y * w; float* o = dst + (size_t)y * w; const float a0 = a[0], aN = a[w - 1];
        for (int x = 0; x < w; x++) o[x] = 0;
        for (int i = -g.r; i <= g.r; i++) {
            const float k = g.k[i + g.r]; const int lo = std::max(0, -i), hi = std::min(w, w - i);
            for (int x = 0; x < lo; x++) o[x] += a0 * k;                       // left edge: clamp to the first sample
            for (int x = lo; x < hi; x++) o[x] += a[x + i] * k;
            for (int x = hi; x < w; x++) o[x] += aN * k;                       // right edge
        }
    }
}
void blurCols(const float* src, float* dst, int w, int h, double s) {        // vertical, edge-clamped
    if (s < .05) { std::copy(src, src + (size_t)w * h, dst); return; }
    Kern g = gaussK(s);
    for (int y = 0; y < h; y++) { float* o = dst + (size_t)y * w;
        for (int x = 0; x < w; x++) o[x] = 0;
        for (int i = -g.r; i <= g.r; i++) { int yy = y + i; yy = yy < 0 ? 0 : yy >= h ? h - 1 : yy; const float* a = src + (size_t)yy * w; float k = g.k[i + g.r]; for (int x = 0; x < w; x++) o[x] += a[x] * k; } }
}
inline void rgb2ycc(float r, float g, float b, float& y, float& cb, float& cr) { y = .299f * r + .587f * g + .114f * b; cb = (b - y) * .564f; cr = (r - y) * .713f; }

// ---- NES NTSC composite (12 phases per colour cycle, 8 samples per PPU pixel; levels from the NESdev wiki "NTSC video") ----
struct NtscTab { float sig[512][12]; float cs[12], sn[12]; };
const NtscTab& ntscTab() {
    static NtscTab T; static bool init = false;
    if (!init) {
        init = true;
        static const float LV[8] = {.350f, .518f, .962f, 1.550f, 1.094f, 1.506f, 1.962f, 1.962f}; const float BLACK = .518f, WHITE = 1.962f, ATT = .746f;
        for (int p = 0; p < 512; p++) for (int ph = 0; ph < 12; ph++) {
            int color = p & 15, level = p >> 4 & 3, emph = p >> 6 & 7; if (color > 13) level = 1;
            float lo = LV[level], hi = LV[4 + level]; if (color == 0) lo = hi; if (color > 12) hi = lo;
            auto in = [&](int c) { return (c + ph) % 12 < 6; };
            float s = in(color) ? hi : lo;
            if (((emph & 1) && in(0xC)) || ((emph & 2) && in(0x4)) || ((emph & 4) && in(0x8))) s *= ATT;
            T.sig[p][ph] = (s - BLACK) / (WHITE - BLACK);
        }
        for (int i = 0; i < 12; i++) { T.cs[i] = (float)std::cos(2 * CAP_PI * i / 12); T.sn[i] = (float)std::sin(2 * CAP_PI * i / 12); }
    }
    return T;
}
// Decode one NES scanline to RGB (0..255 floats) for the CPW picture columns. Calibrated against the "hw" palette, weighted by how often each colour appears in the footage: hue +120 deg, saturation .63, luma gain 1.09 / offset -.04.
// Two ways to feed the composite stage: from the raw palette indices (the NES's own square-wave colours), or, when `rgbRow` is given, from RGB colours that are
// modulated as an ideal NTSC signal (Vs. System games and other RGB PPUs, where an index does not mean a composite colour).
void ntscLine(const uint16_t* row, const uint32_t* rgbRow, uint32_t backdropRGB, int backdropIdx, int phaseLine, float* R, float* G, float* B) {
    const NtscTab& T = ntscTab(); const int PAD = 16, NP = 256 + 2 * PAD, N = NP * 8;
    const bool rgb = rgbRow != nullptr;
    uint16_t pp[NP]; float pY[NP], pI[NP], pQ[NP];
    if (rgb) for (int i = 0; i < NP; i++) {
        int x = i - PAD; uint32_t p = (x < 0 || x > 255) ? backdropRGB : rgbRow[x]; float r = (float)(p & 255), g = (float)(p >> 8 & 255), b = (float)(p >> 16 & 255);
        pY[i] = (.299f * r + .587f * g + .114f * b) / 255; pI[i] = (.596f * r - .274f * g - .322f * b) / 255; pQ[i] = (.211f * r - .523f * g + .312f * b) / 255;
    } else { int emph = row[0] & 0x1c0; for (int i = 0; i < NP; i++) { int x = i - PAD; pp[i] = (x < 0 || x > 255) ? (uint16_t)(backdropIdx | emph) : (uint16_t)(row[x] & 0x1ff); } }
    struct S3 { float y, i, q; };
    static thread_local std::vector<S3> cum; cum.resize(N + 1); cum[0] = {0, 0, 0};
    int ph = ((-PAD * 8) % 12 + 12 + phaseLine) % 12;                                    // colour phase of the first sample, then it just counts up
    for (int n = 0; n < N; n++) {
        const int px = n >> 3; const float v = rgb ? pY[px] + pI[px] * T.cs[ph] + pQ[px] * T.sn[ph] : T.sig[pp[px]][ph]; const S3& c = cum[n];
        cum[n + 1] = {c.y + v, c.i + v * T.cs[ph], c.q + v * T.sn[ph]};
        if (++ph == 12) ph = 0;
    }
    // index path: calibrated against the "hw" palette, weighted by how often each colour appears in the footage (hue +120 deg, saturation .63, luma gain 1.09 / offset -.04);
    // RGB path: the modulation is exact, so the decode is the identity.
    const double th = rgb ? 0 : 120.0 * CAP_PI / 180, ct = std::cos(th), st = std::sin(th), SAT = rgb ? 1 : .63, GY = rgb ? 1 : 1.09, BY = rgb ? 0 : -.04;
    const double step = 8 / CSX, p0 = (CPX0 + .5 - CX0) / CSX * 8 + PAD * 8;
    auto at = [&](double t, S3& o) { if (t < 0) t = 0; if (t > N) t = N; int i = (int)t; if (i >= N) { o = cum[N]; return; } const float f = (float)(t - i); const S3& a = cum[i]; const S3& b = cum[i + 1]; o = {a.y + f * (b.y - a.y), a.i + f * (b.i - a.i), a.q + f * (b.q - a.q)}; };
    for (int c = 0; c < CPW; c++) {
        const double pos = p0 + c * step; S3 lo, hi; at(pos - 6, lo); at(pos + 6, hi);                           // one colour cycle (12 samples) around the column
        double Y = (hi.y - lo.y) / 12, I0 = 2 * (hi.i - lo.i) / 12, Q0 = 2 * (hi.q - lo.q) / 12;
        const double I = SAT * (I0 * ct - Q0 * st), Q = SAT * (I0 * st + Q0 * ct); Y = GY * Y + BY;
        R[c] = (float)((Y + .956 * I + .621 * Q) * 255); G[c] = (float)((Y - .272 * I - .647 * Q) * 255); B[c] = (float)((Y - 1.106 * I + 1.703 * Q) * 255);
    }
}
inline uint8_t clamp8(float v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)(v + .5f); }
}  // namespace

bool videoIsCapture(int filter) { return FILTERS[filter].capture != 0; }
static void captureRender(const uint32_t* fb, const VideoExtra* ex, int mode, VideoFrame& out) {
    const bool ntsc = mode == 2;                                  // composite stage on: from the palette indices when the caller has them, otherwise from the RGB picture
    const CapPrm& P = ntsc ? CAP_NTSC : CAP_RGB;
    const int LN = 240; const size_t nl = (size_t)LN * CPW, np = (size_t)CPW * CH;
    static thread_local std::vector<float> Yb, Cb, Cr, t1, t2, Yh, Yv, ra, lr, lg, lb;     // work buffers, kept between frames
    for (auto* v : {&Yb, &Cb, &Cr, &t1, &t2, &Yh}) v->resize(nl);
    for (auto* v : {&Yv, &ra}) v->resize(np);
    for (auto* v : {&lr, &lg, &lb}) v->resize(CPW);
    float bdR = (float)(ex ? (ex->backdrop & 255) : 0), bdG = (float)(ex ? (ex->backdrop >> 8 & 255) : 0), bdB = (float)(ex ? (ex->backdrop >> 16 & 255) : 0);
    for (int y = 0; y < LN; y++) {
        if (ntsc) ntscLine(ex && ex->pxi ? ex->pxi + (size_t)y * 256 : nullptr, ex && ex->pxi ? nullptr : fb + (size_t)y * 256, ex ? ex->backdrop : 0xFF000000u, ex ? ex->backdropIdx & 63 : 0x0f, (((y + (ex ? ex->parity : 0)) * 4) % 12), lr.data(), lg.data(), lb.data());
        else for (int c = 0; c < CPW; c++) {
            int nx = (int)std::floor((CPX0 + c + .5 - CX0) / CSX);
            if (nx < 0 || nx > 255) { lr[c] = bdR; lg[c] = bdG; lb[c] = bdB; } else { uint32_t p = fb[y * 256 + nx]; lr[c] = (float)(p & 255); lg[c] = (float)(p >> 8 & 255); lb[c] = (float)(p >> 16 & 255); }
        }
        for (int c = 0; c < CPW; c++) rgb2ycc(lr[c], lg[c], lb[c], Yb[y * CPW + c], Cb[y * CPW + c], Cr[y * CPW + c]);
    }
    // Luma: horizontal softness + sharpening per NES line, lines doubled to 480 rows (the picture starts 5 rows above the top: CY0), vertical softness.
    blurRows(Yb.data(), t1.data(), CPW, LN, P.sy);
    if (P.sharp > 0) { blurRows(t1.data(), t2.data(), CPW, LN, P.sharpr); for (size_t i = 0; i < nl; i++) Yh[i] = t1[i] + (float)P.sharp * (t1[i] - t2[i]); } else Yh = t1;
    for (int r = 0; r < CH; r++) { int L = (int)std::floor((r - CY0) / 2); size_t d = (size_t)r * CPW;
        if (L >= 0 && L < LN) std::copy(Yh.begin() + (size_t)L * CPW, Yh.begin() + (size_t)L * CPW + CPW, Yv.begin() + d); else std::fill(Yv.begin() + d, Yv.begin() + d + CPW, 0.f); }
    blurCols(Yv.data(), ra.data(), CPW, CH, P.sv);
    // Chroma is smooth, so it is filtered at half horizontal resolution and at line level (half the output-row sigma), then interpolated back up.
    const int HW = CPW / 2; const size_t nh = (size_t)HW * LN; static thread_local std::vector<float> cb2, cr2, cb3, cr3; for (auto* v : {&cb2, &cr2, &cb3, &cr3}) v->resize(nh);
    for (int y = 0; y < LN; y++) for (int x = 0; x < HW; x++) { size_t s0 = (size_t)y * CPW + 2 * x; cb2[(size_t)y * HW + x] = .5f * (Cb[s0] + Cb[s0 + 1]); cr2[(size_t)y * HW + x] = .5f * (Cr[s0] + Cr[s0 + 1]); }
    blurRows(cb2.data(), cb3.data(), HW, LN, P.sc / 2); blurRows(cr2.data(), cr3.data(), HW, LN, P.sc / 2);
    blurCols(cb3.data(), cb2.data(), HW, LN, P.svc / 2); blurCols(cr3.data(), cr2.data(), HW, LN, P.svc / 2);
    static thread_local std::vector<int> i0; static thread_local std::vector<float> fr; i0.resize(CPW); fr.resize(CPW);
    for (int c = 0; c < CPW; c++) { float u = (c - .5f) * .5f; int i = (int)std::floor(u); fr[c] = u - i; i0[c] = i; }
    std::vector<float>& a = ra;
    out.w = CW; out.h = CH; out.aspect = (double)CW / CH; out.soft = false; out.bgra.assign((size_t)CW * CH, 0xFF000000u);       // pure black bars
    for (int r = 0; r < CH; r++) {
        const int L = (int)std::floor((r - CY0) / 2); if (L < 0 || L >= LN) continue;                         // rows outside the picture stay black
        const float* pb = cb2.data() + (size_t)L * HW; const float* pr = cr2.data() + (size_t)L * HW; uint32_t* o = out.bgra.data() + (size_t)r * CW + CPX0; const float* yy = a.data() + (size_t)r * CPW;
        for (int c = 0; c < CPW; c++) {
            const int i = i0[c], ia = i < 0 ? 0 : i, ib = i + 1 >= HW ? HW - 1 : i + 1; const float f = fr[c];
            const float y = yy[c], cb = pb[ia] + f * (pb[ib] - pb[ia]), cr = pr[ia] + f * (pr[ib] - pr[ia]);
            float R = y + cr * (1 / .713f), B = y + cb * (1 / .564f), G = (y - .299f * R - .114f * B) * (1 / .587f);
            o[c] = 0xFF000000u | (uint32_t)clamp8(R) << 16 | (uint32_t)clamp8(G) << 8 | clamp8(B);
        }
    }
}

void videoRender(const uint32_t* fb, int filter, int cL, int cT, int cR, int cB, VideoFrame& out, const VideoExtra* ex) {
    if (FILTERS[filter].capture) { captureRender(fb, ex, FILTERS[filter].capture, out); return; }
    const FilterDef& F = FILTERS[filter]; static std::vector<uint32_t> s1; std::vector<uint32_t> tmp; const uint32_t* s = fb;
    if (F.stage1) { s1.resize(61440); stage1(F.stage1, fb, s1.data()); s = s1.data(); }
    int cw = 256 - cL - cR, ch = 240 - cT - cB; out.soft = F.soft; out.aspect = 0;
    if (F.mask >= 0) {
        const float* m = maskOf(F.mask); out.w = cw * 3; out.h = ch * 3; out.bgra.resize((size_t)out.w * out.h);
        for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) {
            uint32_t p = s[(y + cT) * 256 + x + cL]; int r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255;
            for (int dy = 0; dy < 3; dy++) { uint32_t* row = &out.bgra[(size_t)(y * 3 + dy) * out.w + x * 3]; for (int dx = 0; dx < 3; dx++) { int k = (dy * 3 + dx) * 3; float R = r * m[k], G = g * m[k + 1], B = b * m[k + 2]; row[dx] = 0xFF000000u | (B > 255 ? 255u : (uint32_t)B) << 16 | (G > 255 ? 255u : (uint32_t)G) << 8 | (R > 255 ? 255u : (uint32_t)R); } }
        }
        for (auto& c : out.bgra) c = swapRB(c);
    } else {
        out.w = cw; out.h = ch; out.bgra.resize((size_t)cw * ch);
        for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) out.bgra[(size_t)y * cw + x] = swapRB(s[(y + cT) * 256 + x + cL]);
    }
}
void scaleBilinear(const uint32_t* src, int sw, int sh, uint32_t* dst, int dw, int dh, bool sharp) {
    double sx = (double)dw / sw, sy = (double)dh / sh, kx = sharp ? sx / std::max(1.0, std::floor(sx)) : 1, ky = sharp ? sy / std::max(1.0, std::floor(sy)) : 1;
    std::vector<int> x0(dw), x1(dw); std::vector<float> fx(dw);
    for (int x = 0; x < dw; x++) { double p = (x + .5) / sx, ip = std::floor(p), f = p - ip; f = sharp ? std::min(1.0, std::max(0.0, (f - .5) * kx + .5)) : f; if (!sharp) { p -= .5; ip = std::floor(p); f = p - ip; } int a = (int)ip; x0[x] = std::max(0, std::min(sw - 1, a)); x1[x] = std::max(0, std::min(sw - 1, a + 1)); fx[x] = (float)f; }
    for (int y = 0; y < dh; y++) {
        double p = (y + .5) / sy, ip = std::floor(p), f = p - ip; f = sharp ? std::min(1.0, std::max(0.0, (f - .5) * ky + .5)) : f; if (!sharp) { p -= .5; ip = std::floor(p); f = p - ip; }
        int a = (int)ip, y0 = std::max(0, std::min(sh - 1, a)), y1 = std::max(0, std::min(sh - 1, a + 1)); float fy = (float)f; const uint32_t *r0 = src + (size_t)y0 * sw, *r1 = src + (size_t)y1 * sw; uint32_t* d = dst + (size_t)y * dw;
        for (int x = 0; x < dw; x++) {
            uint32_t p00 = r0[x0[x]], p01 = r0[x1[x]], p10 = r1[x0[x]], p11 = r1[x1[x]]; float u = fx[x]; uint32_t o = 0xFF000000u;
            for (int sh_ = 0; sh_ < 24; sh_ += 8) { float t0 = (float)(p00 >> sh_ & 255) * (1 - u) + (float)(p01 >> sh_ & 255) * u, t1 = (float)(p10 >> sh_ & 255) * (1 - u) + (float)(p11 >> sh_ & 255) * u; o |= (uint32_t)(t0 * (1 - fy) + t1 * fy + .5f) << sh_; }
            d[x] = o;
        }
    }
}
