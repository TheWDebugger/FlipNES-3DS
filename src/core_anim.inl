// Included by nes_core.cpp (after core_studybox.inl). Playback of .nesanim files (see nesanim.h).
//
//   Picture : the PPU keeps running (it renders nothing); at the end of every emulated frame the current animation frame is written over
//             fb / pxi, so palette changes, filters, screenshots, GIF recording and rewind all work as they do for a game.
//   NSF     : the tune runs on the real emulated 6502 and APU. The cartridge is a mapper 31 image that holds the NSF data, and a small
//             driver (nanim::makeCart) answers reads at $5400-$54FF and at the vectors $FFFA-$FFFF: RESET clears memory, sets the banks and
//             calls INIT; every NMI calls PLAY as many times as the tune's play speed asks for ($54E0 holds that number for the frame).
//   PCM     : mixed into the output sample by sample, like the Study Box tape audio; the position is re-synchronised with the picture
//             clock at the start of every frame (fast forward, rewind and loading states all keep it in step).
namespace nes {

static bool animOn = false;                                  // a .nesanim is loaded
static nanim::File animF;
static std::vector<int16_t> animPcm; static double animPcmRate = 44100, animPcmPos = 0;
double animVol = 0.5;                                        // PCM level relative to full scale
static std::vector<double> animCum; static std::vector<int> animKey;
static u8 animBuf[nanim::PIXELS]; static int animBufIdx = -1, animFrameNow = 0;
static double animTime = 0;                                  // milliseconds of picture time since the start (never wraps)
static bool animEnded = false, animMute = false; static long animLastLoop = 0;
static bool nsfDrv = false, nsfHalt = false; static u8 nsfCode[256]; static int nsfCalls = 1; static double nsfAcc = 0, nsfPlayUs = 16639;
static bool animNsf = false; static std::string animNsfWarn;
static void softResetKeepMovie();
static bool loadRomImpl(const uint8_t* d, size_t n, std::string& err);

static inline int animDrvRd(int a) {
    if (a >= 0xFFFA) { int i = a - 0xFFFA; if (i < 2) return i == 0 ? (nsfHalt ? 0xD0 : 0xA0) : 0x54; return (i & 1) ? 0x54 : (i < 4 ? 0x00 : 0xD0); }
    if (a == 0x54E0) return nsfCalls;
    return nsfCode[a & 255];
}

static void animClear() { animOn = false; nsfDrv = false; }
static void animTimeReset() {
    animTime = 0; animEnded = false; animMute = false; nsfHalt = false; animLastLoop = 0; animPcmPos = 0; nsfAcc = 0; animBufIdx = -1; animFrameNow = 0; nsfCalls = 1;
}

static double animPcmMs() { return animPcm.empty() ? 0 : animPcm.size() * 1000.0 / animPcmRate; }
static double animAudioMs() {                                // where the PCM track should be, in ms, for the current picture time
    double t = animTime, D = animF.totalMs;
    if (animF.loopMode == nanim::LOOP_AUDIO_LOOPS) { double pd = animPcmMs(); return pd > 0 ? std::fmod(t, pd) : t; }
    if (animF.loopMode == nanim::LOOP_ALL_TOGETHER) return D > 0 ? std::fmod(t, D) : t;
    return t;
}

// one output sample of the PCM track (called from the APU mixer once per output sample)
static double animPcmNext() {
    size_t N = animPcm.size(); if (!animOn || !N || animMute || outRate <= 0) return 0;
    double p = animPcmPos; animPcmPos += animPcmRate / outRate;
    if (animF.loopMode == nanim::LOOP_AUDIO_LOOPS) { if (animPcmPos >= (double)N) animPcmPos -= (double)N; if (p >= (double)N) p -= (double)N; }
    if (p < 0 || p >= (double)N - 1) return 0;
    size_t i = (size_t)p; double fr = p - (double)i;
    return ((double)animPcm[i] + ((double)animPcm[i + 1] - (double)animPcm[i]) * fr) / 32768.0 * animVol;
}

// index of the animation frame shown at picture time t (also updates the loop bookkeeping)
static int animFrameAt(double t) {
    size_t n = animCum.size(); if (!n) return 0; double D = animCum.back();
    if (D <= 0) return 0;
    if (animF.loopCount > 0 && t >= D * animF.loopCount) return (int)n - 1;
    double m = std::fmod(t, D); size_t i = (size_t)(std::upper_bound(animCum.begin(), animCum.end(), m) - animCum.begin());
    return (int)std::min(i, n - 1);
}
static void animShow(int idx) {
    if (idx != animBufIdx) {
        int k = animKey[idx], start = (animBufIdx >= k && animBufIdx < idx) ? animBufIdx + 1 : k;
        for (int i = start; i <= idx; i++) nanim::decodeFrame(animF, i, animBuf);
        animBufIdx = idx;
    }
    animFrameNow = idx;
}

static void animPre() {                                      // start of every emulated frame
    double D = (double)animF.totalMs;
    animEnded = animF.loopCount > 0 && D > 0 && animTime >= D * animF.loopCount;
    long lp = D > 0 ? (long)(animTime / D) : 0;
    if (animF.loopMode == nanim::LOOP_ALL_TOGETHER) {
        if (animEnded) { animMute = true; if (!nsfHalt) { nsfHalt = true; apuW(0x4015, 0); } }
        else if (lp != animLastLoop) { animLastLoop = lp; nsfHalt = false; nsfAcc = 0; softResetKeepMovie(); }
    }
    if (nsfHalt) nsfCalls = 0;
    else {
        double r = FT * 1000.0 / nsfPlayUs;
        if (std::fabs(r - 1) < 0.02) nsfCalls = 1; else { nsfAcc += r; nsfCalls = std::min(8, (int)nsfAcc); nsfAcc -= (int)nsfAcc; }
    }
    if (!animPcm.empty() && !animMute) {
        double N = (double)animPcm.size(), target = animAudioMs() * animPcmRate / 1000.0, d = animPcmPos - target;
        if (animF.loopMode == nanim::LOOP_AUDIO_LOOPS) d = std::fmod(d + 1.5 * N, N) - 0.5 * N;
        if (std::fabs(d) > animPcmRate * 0.04) animPcmPos = target;
    }
}
static void animPost() {                                     // end of every emulated frame: draw the picture, advance the clock
    animShow(animFrameAt(animTime));
    for (int i = 0; i < nanim::PIXELS; i++) { int v = animBuf[i]; pxi[i] = (u16)v; fb[i] = pcol(v); }
    animTime += FT;
}

static bool animDecodePcm(const nanim::File& f, std::vector<int16_t>& out, double& rate, std::string& err) {
    const u8* p = f.data.data() + f.pcmOff;
    if (f.pcmKind == 0) { out.resize(f.pcmCount); for (size_t i = 0; i < out.size(); i++) out[i] = (int16_t)(p[2 * i] | p[2 * i + 1] << 8); rate = f.pcmRate; return true; }
    std::vector<float> fl; double r = 0;
    if (!sbDecodeFlac(p, f.pcmLen, fl, r)) { err = "The FLAC audio track in this .nesanim file could not be decoded."; return false; }
    out.resize(fl.size()); for (size_t i = 0; i < fl.size(); i++) { double x = std::floor(fl[i] * 32768.0 + 0.5); out[i] = (int16_t)std::max(-32768.0, std::min(32767.0, x)); }
    rate = r > 0 ? r : f.pcmRate; return true;
}

static bool animLoadImpl(const u8* d, size_t n, std::string& err) {
    nanim::File f; if (!nanim::parse(d, n, f, err)) return false;
    std::vector<int16_t> pcm; double prate = 0; if (f.hasPcm && !animDecodePcm(f, pcm, prate, err)) return false;
    std::vector<u8> ines; nanim::Driver drv;
    if (!nanim::makeCart(f.hasNsf ? f.data.data() + f.nsfOff : nullptr, f.hasNsf ? f.nsfLen : 0, f.nsfSong, f.region, ines, drv, err)) return false;
    std::string warn;
    if (f.hasNsf) { nanim::NsfInfo ni; std::string e; if (nanim::nsfParse(f.data.data() + f.nsfOff, f.nsfLen, ni, e)) { std::string ex = nanim::nsfExpansionNames(ni.expansion); if (!ex.empty()) warn = "This NSF uses expansion audio (" + ex + "), which is not played."; } }
    bool oldOn = animOn, oldDrv = nsfDrv; animOn = false; nsfDrv = false;
    std::string e2; if (!loadRomImpl(ines.data(), ines.size(), e2)) { animOn = oldOn; nsfDrv = oldDrv; err = e2; return false; }
    animF = std::move(f); animPcm.swap(pcm); animPcmRate = prate > 0 ? prate : (double)animF.pcmRate;
    animCum.assign(animF.frames.size(), 0); animKey.assign(animF.frames.size(), 0); double acc = 0;
    for (size_t i = 0; i < animF.frames.size(); i++) { acc += animF.frames[i].delayMs; animCum[i] = acc; animKey[i] = (animF.frames[i].type == nanim::FR_RAW || animF.frames[i].type == nanim::FR_KEY) ? (int)i : animKey[i - 1]; }
    memcpy(nsfCode, drv.code, 256); nsfPlayUs = drv.playUs; animNsf = animF.hasNsf; animNsfWarn = warn;
    setRegionImpl(animF.region);
    romName = animF.title.empty() ? "animation.nesanim" : animF.title + ".nesanim"; romId = "NANM" + hex32(fnv32(d, n));
    hasBattery = false; animTimeReset(); memset(animBuf, 0, sizeof animBuf);
    nsfDrv = true; animOn = true;
    hardReset();
    if (!warn.empty()) msg(warn);
    return true;
}

// ---- public interface ---------------------------------------------------------------------------------------------
bool isNesAnim(const uint8_t* d, size_t n) { return nanim::isNesAnim(d, n); }
bool animIsActive() { return animOn; }
void animRestart() { if (!animOn) return; animTimeReset(); softResetKeepMovie(); }
void animSetVolume(double v) { animVol = std::max(0.0, std::min(1.0, v)); }
bool animGetPalette(uint32_t rgb[64]) { if (!animOn || !animF.hasPal) return false; memcpy(rgb, animF.pal, 64 * sizeof(uint32_t)); return true; }
AnimStatus animStatus() {
    AnimStatus s; if (!animOn) return s;
    s.active = true; s.hasPcm = !animPcm.empty(); s.hasNsf = animNsf; s.frame = animFrameNow; s.frames = (int)animF.frames.size(); s.loopMode = animF.loopMode; s.loopCount = animF.loopCount;
    double D = animF.totalMs; s.totalSeconds = D / 1000.0; s.seconds = D > 0 ? std::fmod(animTime, D) / 1000.0 : 0; s.loopsDone = D > 0 ? (int)(animTime / D) : 0; s.ended = animEnded;
    s.title = animF.title; s.paletteId = animF.palId; s.hasPalette = animF.hasPal; s.paletteMatch = animF.palMatch; s.warning = animNsfWarn; return s;
}
std::string animInfo() { return animOn ? nanim::describe(animF) + (animNsfWarn.empty() ? "" : "Note: " + animNsfWarn + "\n") : std::string(); }

}  // namespace nes
