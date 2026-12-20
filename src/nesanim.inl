// Included by nes_core.cpp (and so linked into everything that uses the core). The .nesanim container: parsing, building, run-length coding,
// NSF header parsing and the 6502 driver that plays an NSF. See nesanim.h for the layout and docs/NESANIM_FORMAT.md for the details.
#include <cstring>
#include <cstdio>
#include <algorithm>
#include "nesanim.h"

namespace nanim {

static inline uint32_t g32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static inline int g16(const uint8_t* p) { return p[0] | p[1] << 8; }
static inline void p32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; i++) o.push_back((uint8_t)(v >> (8 * i))); }
static inline void p16(std::vector<uint8_t>& o, uint32_t v) { o.push_back((uint8_t)v); o.push_back((uint8_t)(v >> 8)); }

uint32_t crc32(const uint8_t* d, size_t n) {
    static uint32_t T[256]; static bool init = false;
    if (!init) { for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; T[i] = c; } init = true; }
    uint32_t c = 0xFFFFFFFFu; for (size_t i = 0; i < n; i++) c = T[(c ^ d[i]) & 255] ^ (c >> 8); return ~c;
}

bool isNesAnim(const uint8_t* d, size_t n) { return n >= 8 && d[0] == 'N' && d[1] == 'A' && d[2] == 'N' && d[3] == 'M'; }

// ---- run-length coding (packbits style) ----------------------------------------------------------------------------
// control byte c < 128: c+1 literal bytes follow; c >= 128: the next byte repeats (c-128)+2 times (2..129).
void rleEncode(const uint8_t* s, size_t n, std::vector<uint8_t>& out) {
    size_t i = 0;
    while (i < n) {
        size_t r = 1; while (i + r < n && s[i + r] == s[i] && r < 129) r++;
        if (r >= 2) { out.push_back((uint8_t)(128 + (r - 2))); out.push_back(s[i]); i += r; continue; }
        size_t j = i + 1;
        while (j < n && j - i < 128) { if (j + 2 < n && s[j] == s[j + 1] && s[j] == s[j + 2]) break; j++; }
        out.push_back((uint8_t)(j - i - 1)); out.insert(out.end(), s + i, s + j); i = j;
    }
}
bool rleDecode(const uint8_t* s, size_t n, uint8_t* out, size_t outN) {
    size_t i = 0, o = 0;
    while (i < n && o < outN) {
        int c = s[i++];
        if (c < 128) { size_t k = (size_t)c + 1; if (i + k > n || o + k > outN) return false; memcpy(out + o, s + i, k); i += k; o += k; }
        else { size_t k = (size_t)(c - 128) + 2; if (i >= n || o + k > outN) return false; memset(out + o, s[i++], k); o += k; }
    }
    return o == outN;
}

// ---- parsing -------------------------------------------------------------------------------------------------------
bool parse(const uint8_t* d, size_t n, File& f, std::string& err) {
    f = File();
    if (!isNesAnim(d, n)) { err = "This is not a .nesanim file."; return false; }
    if (d[4] == 0 || d[4] > VERSION) { err = "This .nesanim file is version " + std::to_string((int)d[4]) + "; this program understands version " + std::to_string(VERSION) + "."; return false; }
    f.version = d[4]; f.data.assign(d, d + n);
    size_t pos = 8; bool gotInfo = false, gotVideo = false;
    while (pos + 8 <= n) {
        const uint8_t* ch = d + pos; uint32_t len = g32(ch + 4); size_t body = pos + 8;
        if (len > n - body) { err = "The file is truncated (a chunk runs past the end)."; return false; }
        const uint8_t* p = d + body; char tag[5] = {(char)ch[0], (char)ch[1], (char)ch[2], (char)ch[3], 0};
        if (!strcmp(tag, "INFO")) {
            if (len < 20) { err = "The INFO chunk is too short."; return false; }
            f.region = p[0] ? 1 : 0; f.loopMode = p[1]; f.loopCount = g16(p + 2); f.width = g16(p + 4); f.height = g16(p + 6); f.frameCount = g32(p + 8); f.totalMs = g32(p + 12); f.palMatch = p[16];
            if (f.loopMode > 2) f.loopMode = 0;
            size_t q = 17; int l1 = p[q++]; if (q + l1 + 1 > len) { err = "The INFO chunk is damaged."; return false; }
            f.palId.assign((const char*)p + q, l1); q += l1; int l2 = p[q++]; if (q + l2 > len) { err = "The INFO chunk is damaged."; return false; }
            f.title.assign((const char*)p + q, l2); gotInfo = true;
        } else if (!strcmp(tag, "PAL ")) {
            if (len < 192) { err = "The PAL chunk is too short."; return false; }
            for (int i = 0; i < 64; i++) f.pal[i] = (uint32_t)p[i * 3] << 16 | p[i * 3 + 1] << 8 | p[i * 3 + 2];
            f.hasPal = true;
        } else if (!strcmp(tag, "VIDE")) {
            if (len < 4) { err = "The VIDE chunk is too short."; return false; }
            uint32_t cnt = g32(p); if (cnt == 0 || cnt > 200000) { err = "The picture has no frames (or an unreasonable number of them)."; return false; }
            size_t q = 4; f.frames.clear(); f.frames.reserve(cnt);
            for (uint32_t i = 0; i < cnt; i++) {
                if (q + 7 > len) { err = "The frame table is truncated."; return false; }
                FrameRef fr; fr.delayMs = (uint16_t)g16(p + q); fr.type = p[q + 2]; fr.size = g32(p + q + 3); q += 7;
                if (fr.size > len - q) { err = "Frame " + std::to_string(i + 1) + " runs past the end of the picture data."; return false; }
                if (fr.type > FR_SAME) { err = "Frame " + std::to_string(i + 1) + " has an unknown type."; return false; }
                if (fr.type == FR_RAW && fr.size != (uint32_t)PIXELS) { err = "Frame " + std::to_string(i + 1) + " has the wrong size."; return false; }
                if (i == 0 && (fr.type == FR_DELTA || fr.type == FR_SAME)) { err = "The first frame is not a complete picture."; return false; }
                if (fr.delayMs == 0) fr.delayMs = 100;
                fr.off = (uint32_t)(body + q); q += fr.size; f.frames.push_back(fr);
            }
            gotVideo = true;
        } else if (!strcmp(tag, "NSF ")) {
            if (len < 4 + 0x80) { err = "The NSF chunk is too short."; return false; }
            f.hasNsf = true; f.nsfSong = std::max(1, (int)p[0]); f.nsfOff = body + 4; f.nsfLen = len - 4;
        } else if (!strcmp(tag, "PCM ")) {
            if (len < 12) { err = "The PCM chunk is too short."; return false; }
            f.hasPcm = true; f.pcmKind = p[0]; f.pcmRate = g32(p + 4); f.pcmCount = g32(p + 8); f.pcmOff = body + 12; f.pcmLen = len - 12;
            if (f.pcmKind > 1) { err = "The PCM track uses an unknown encoding."; return false; }
            if (f.pcmRate < 1000 || f.pcmRate > 384000) { err = "The PCM track has an unreasonable sample rate."; return false; }
            if (f.pcmKind == 0 && (uint64_t)f.pcmCount * 2 > f.pcmLen) { err = "The PCM track is truncated."; return false; }
        } else if (!strcmp(tag, "META")) f.meta.assign((const char*)p, len);
        else if (!strcmp(tag, "CRC ")) {
            if (len >= 4) { if (g32(p) != crc32(d, pos)) { err = "The file is damaged (checksum mismatch)."; return false; } f.crcChecked = true; }
        }
        pos = body + len;
    }
    if (!gotInfo) { err = "The file has no INFO chunk."; return false; }
    if (!gotVideo) { err = "The file has no picture data."; return false; }
    if (f.frames.size() != f.frameCount) { err = "The frame count in the header does not match the picture data."; return false; }
    if (f.width != W || f.height != H) { err = "The picture is " + std::to_string(f.width) + "x" + std::to_string(f.height) + ", not 256x240."; return false; }
    uint64_t tot = 0; for (auto& fr : f.frames) tot += fr.delayMs; f.totalMs = (uint32_t)std::min<uint64_t>(tot, 0xFFFFFFFFu);
    return true;
}

bool decodeFrame(const File& f, int idx, uint8_t* buf) {
    if (idx < 0 || (size_t)idx >= f.frames.size()) return false;
    const FrameRef& fr = f.frames[idx]; const uint8_t* p = f.data.data() + fr.off;
    switch (fr.type) {
    case FR_SAME: return true;
    case FR_RAW: for (int i = 0; i < PIXELS; i++) buf[i] = p[i] & 63; return true;
    case FR_KEY: { if (!rleDecode(p, fr.size, buf, PIXELS)) return false; for (int i = 0; i < PIXELS; i++) buf[i] &= 63; return true; }
    case FR_DELTA: {
        static thread_local std::vector<uint8_t> t; t.resize(PIXELS);
        if (!rleDecode(p, fr.size, t.data(), PIXELS)) return false;
        for (int i = 0; i < PIXELS; i++) if (t[i] != 0xFF) buf[i] = t[i] & 63;
        return true;
    }
    }
    return false;
}

static std::string clock_(double sec) { char b[32]; int s = (int)sec; snprintf(b, sizeof b, "%d:%02d.%d", s / 60, s % 60, (int)((sec - s) * 10)); return b; }

std::string describe(const File& f) {
    std::string o; char b[256];
    if (!f.title.empty()) o += "Title: " + f.title + "\n";
    snprintf(b, sizeof b, "Picture: %ux%u, %u frames, %s", (unsigned)f.width, (unsigned)f.height, (unsigned)f.frameCount, clock_(f.totalMs / 1000.0).c_str()); o += b;
    if (f.loopCount == 0) o += ", loops forever\n"; else { snprintf(b, sizeof b, ", plays %d time%s\n", f.loopCount, f.loopCount == 1 ? "" : "s"); o += b; }
    o += std::string("Region: ") + (f.region ? "PAL (50 Hz)" : "NTSC (60 Hz)") + "\n";
    if (f.hasPal || !f.palId.empty()) { snprintf(b, sizeof b, "Palette: %s (%d%% of the pixels matched it exactly)\n", f.palId.empty() ? "stored in the file" : f.palId.c_str(), f.palMatch); o += b; }
    if (f.hasNsf) { NsfInfo ni; std::string e; if (nsfParse(f.data.data() + f.nsfOff, f.nsfLen, ni, e)) { snprintf(b, sizeof b, "NSF: \"%s\" by %s, song %d of %d\n", ni.title.c_str(), ni.artist.c_str(), f.nsfSong, ni.songs); o += b; std::string ex = nsfExpansionNames(ni.expansion); if (!ex.empty()) o += "  expansion audio (" + ex + ") is not played\n"; } else o += "NSF: damaged (" + e + ")\n"; }
    if (f.hasPcm) { snprintf(b, sizeof b, "PCM: %s, %u Hz, %s\n", f.pcmKind ? "FLAC" : "16-bit", (unsigned)f.pcmRate, clock_((double)f.pcmCount / f.pcmRate).c_str()); o += b; }
    if (!f.hasNsf && !f.hasPcm) o += "Audio: none\n";
    if (f.hasNsf || f.hasPcm) { static const char* LM[] = {"audio plays once, the picture loops", "the PCM track loops by itself, the picture loops by itself", "everything restarts when the picture loops"}; o += std::string("Looping: ") + LM[f.loopMode % 3] + "\n"; }
    snprintf(b, sizeof b, "File size: %u KB%s\n", (unsigned)((f.data.size() + 1023) / 1024), f.crcChecked ? ", checksum OK" : ""); o += b;
    return o;
}

// ---- building ------------------------------------------------------------------------------------------------------
static void chunk(std::vector<uint8_t>& o, const char* tag, const std::vector<uint8_t>& body) { o.insert(o.end(), tag, tag + 4); p32(o, (uint32_t)body.size()); o.insert(o.end(), body.begin(), body.end()); }

void VideoEncoder::add(const uint8_t* idx, int delayMs) {
    int d = std::max(1, std::min(65535, delayMs)); std::vector<uint8_t>* best = nullptr; int type = FR_RAW;
    prev_.swap(cur_); cur_.assign(idx, idx + PIXELS); for (auto& v : cur_) v &= 63;     // cur_: this frame (indices only), prev_: the previous one
    if (n_ > 0 && cur_ == prev_) type = FR_SAME;
    else {
        rle_.clear(); rleEncode(cur_.data(), cur_.size(), rle_);
        if (rle_.size() < (size_t)PIXELS) { best = &rle_; type = FR_KEY; } else { best = &cur_; type = FR_RAW; }
        if (n_ > 0 && (int)(n_ % ki_) != 0) {
            std::vector<uint8_t> dl(PIXELS); for (int k = 0; k < PIXELS; k++) dl[k] = cur_[k] == prev_[k] ? 0xFF : cur_[k];
            del_.clear(); rleEncode(dl.data(), dl.size(), del_);
            if (del_.size() < best->size()) { best = &del_; type = FR_DELTA; }
        }
    }
    p16(body_, (uint32_t)d); body_.push_back((uint8_t)type); p32(body_, (uint32_t)(type == FR_SAME ? 0 : best->size()));
    if (type != FR_SAME) body_.insert(body_.end(), best->begin(), best->end());
    n_++; ms_ += (uint64_t)d;
}

bool build(const BuildIn& in, std::vector<uint8_t>& out, std::string& err) {
    if (!in.video || in.video->frames() == 0) { err = "There are no frames."; return false; }
    if (in.video->frames() > 200000) { err = "Too many frames."; return false; }
    out.clear(); out.insert(out.end(), {'N', 'A', 'N', 'M', (uint8_t)VERSION, 0, 0, 0});
    std::vector<uint8_t> info; info.push_back(in.region ? 1 : 0); info.push_back((uint8_t)in.loopMode); p16(info, (uint32_t)in.loopCount); p16(info, W); p16(info, H);
    p32(info, in.video->frames()); p32(info, (uint32_t)std::min<uint64_t>(in.video->totalMs(), 0xFFFFFFFFu)); info.push_back((uint8_t)std::max(0, std::min(100, in.palMatch)));
    std::string pid = in.palId.substr(0, 255), ttl = in.title.substr(0, 255);
    info.push_back((uint8_t)pid.size()); info.insert(info.end(), pid.begin(), pid.end()); info.push_back((uint8_t)ttl.size()); info.insert(info.end(), ttl.begin(), ttl.end());
    chunk(out, "INFO", info);
    if (in.hasPal) { std::vector<uint8_t> pl; for (int i = 0; i < 64; i++) { pl.push_back((uint8_t)(in.pal[i] >> 16)); pl.push_back((uint8_t)(in.pal[i] >> 8)); pl.push_back((uint8_t)in.pal[i]); } chunk(out, "PAL ", pl); }
    out.insert(out.end(), {'V', 'I', 'D', 'E'}); p32(out, (uint32_t)(4 + in.video->body().size())); p32(out, in.video->frames()); out.insert(out.end(), in.video->body().begin(), in.video->body().end());
    if (!in.nsf.empty()) { std::vector<uint8_t> b; b.push_back((uint8_t)std::max(1, std::min(255, in.nsfSong))); b.insert(b.end(), 3, 0); b.insert(b.end(), in.nsf.begin(), in.nsf.end()); chunk(out, "NSF ", b); }
    if (in.hasPcm) { std::vector<uint8_t> b; b.push_back((uint8_t)in.pcmKind); b.insert(b.end(), 3, 0); p32(b, in.pcmRate); p32(b, in.pcmCount); b.insert(b.end(), in.pcmData.begin(), in.pcmData.end()); chunk(out, "PCM ", b); }
    if (!in.meta.empty()) chunk(out, "META", std::vector<uint8_t>(in.meta.begin(), in.meta.end()));
    if (out.size() > 0x7FFFFFF0u) { err = "The result is larger than 2 GB."; return false; }
    uint32_t c = crc32(out.data(), out.size()); out.insert(out.end(), {'C', 'R', 'C', ' '}); p32(out, 4); p32(out, c);
    return true;
}

// ---- NSF -----------------------------------------------------------------------------------------------------------
bool nsfParse(const uint8_t* d, size_t n, NsfInfo& o, std::string& err) {
    o = NsfInfo();
    if (n < 0x81 || memcmp(d, "NESM\x1A", 5) != 0) { err = "That is not an NSF file (no NESM header)."; return false; }
    o.version = d[5]; o.songs = std::max(1, (int)d[6]); o.start = d[7] < 1 || d[7] > o.songs ? 1 : d[7];
    o.load = g16(d + 8); o.init = g16(d + 10); o.play = g16(d + 12);
    auto str = [&](size_t a) { std::string s((const char*)d + a, 32); size_t z = s.find('\0'); if (z != std::string::npos) s.resize(z); return s; };
    o.title = str(0x0E); o.artist = str(0x2E); o.copyright = str(0x4E);
    o.ntscUs = g16(d + 0x6E); o.palUs = g16(d + 0x78); if (o.ntscUs < 1000 || o.ntscUs > 60000) o.ntscUs = 16639; if (o.palUs < 1000 || o.palUs > 60000) o.palUs = 19997;
    for (int i = 0; i < 8; i++) { o.banks[i] = d[0x70 + i]; if (o.banks[i]) o.banked = true; }
    o.flags = d[0x7A]; o.expansion = d[0x7B] & 0x3F; o.dataOff = 0x80; o.dataLen = n - 0x80;
    if (o.version >= 2) { size_t l = d[0x7D] | d[0x7E] << 8 | (size_t)d[0x7F] << 16; if (l && l <= n - 0x80) o.dataLen = l; }
    if (o.load < 0x8000) { err = "This NSF loads below $8000 (" + std::string(o.expansion & 4 ? "it needs the FDS expansion" : "unsupported layout") + "), which is not supported."; return false; }
    if (o.init < 0x8000 || o.play < 0x8000) { err = "This NSF has INIT/PLAY addresses below $8000, which is not supported."; return false; }
    if (o.dataLen == 0) { err = "This NSF contains no program data."; return false; }
    return true;
}
std::string nsfExpansionNames(int b) {
    static const char* N[6] = {"VRC6", "VRC7", "FDS", "MMC5", "Namco 163", "Sunsoft 5B"}; std::string s;
    for (int i = 0; i < 6; i++) if (b >> i & 1) { if (!s.empty()) s += ", "; s += N[i]; }
    return s;
}

// The driver, assembled by hand. It lives at $5400-$54FF (the core answers reads there) with the vectors at $FFFA-$FFFF:
//   $5400 RESET  : clear $6000-$7FFF and $0000-$07FF, silence the APU ($4015 = $0F, $4017 = $40), set the eight 4 KB banks ($5FF8-$5FFF),
//                  A = song - 1, X = region, JSR INIT, enable NMI, then spin
//   $54A0 NMI    : the core puts the number of PLAY calls for this frame at $54E0 (usually 1; the tune's play speed decides); JSR PLAY that often
//   $54D0 IRQ    : RTI
static bool emitDriver(Driver& d, const uint8_t banks[8], int song0, int region, int init, int play, int playUs) {
    std::vector<uint8_t> c; auto B = [&](std::initializer_list<int> v) { for (int x : v) c.push_back((uint8_t)x); };
    auto here = [&]() { return (int)c.size(); };
    auto bk = [&](int opc, int target) { B({opc, (target - (here() + 2)) & 255}); };
    B({0x78, 0xD8, 0xA2, 0xFF, 0x9A});                                   // SEI CLD LDX #$FF TXS
    B({0xA9, 0x00, 0x8D, 0x00, 0x20, 0x8D, 0x01, 0x20});                 // LDA #0  STA $2000  STA $2001
    B({0x85, 0xFE, 0xA2, 0x60, 0x86, 0xFF, 0xA8});                       // STA $FE  LDX #$60  STX $FF  TAY      ($FE/$FF = $6000)
    int wl = here(); B({0x91, 0xFE, 0xC8}); bk(0xD0, wl);                // wl: STA ($FE),Y  INY  BNE wl
    B({0xE6, 0xFF, 0xA6, 0xFF, 0xE0, 0x80}); bk(0xD0, wl);               // INC $FF  LDX $FF  CPX #$80  BNE wl
    B({0xA2, 0x00}); int rc = here();                                    // LDX #0
    for (int pg = 0; pg < 8; pg++) B({0x9D, 0x00, pg});                  // rc: STA $0000,X ... STA $0700,X
    B({0xE8}); bk(0xD0, rc);                                             // INX  BNE rc
    B({0xA2, 0x13}); int ap = here(); B({0x9D, 0x00, 0x40, 0xCA}); bk(0x10, ap);   // LDX #$13  ap: STA $4000,X  DEX  BPL ap
    B({0xA9, 0x0F, 0x8D, 0x15, 0x40, 0xA9, 0x40, 0x8D, 0x17, 0x40});     // $4015 = $0F  $4017 = $40
    for (int i = 0; i < 8; i++) B({0xA9, banks[i], 0x8D, 0xF8 + i, 0x5F});      // LDA #bank  STA $5FF8+i
    B({0xA9, song0 & 255, 0xA2, region ? 1 : 0, 0x20, init & 255, init >> 8});  // LDA #song  LDX #region  JSR INIT
    B({0xA9, 0x80, 0x8D, 0x00, 0x20});                                   // LDA #$80  STA $2000
    int spin = 0x5400 + here(); B({0x4C, spin & 255, spin >> 8});        // JMP *
    if (here() > 0xA0) return false;                                     // (never: the RESET code is about 135 bytes)
    c.resize(0xA0, 0);
    B({0xAD, 0xE0, 0x54}); int beq = here(); B({0xF0, 0x00});            // NMI: LDA $54E0  BEQ done
    int lp = here(); B({0x48, 0x20, play & 255, play >> 8, 0x68, 0x38, 0xE9, 0x01}); bk(0xD0, lp);   // lp: PHA JSR PLAY PLA SEC SBC #1 BNE lp
    c[beq + 1] = (uint8_t)(here() - (beq + 2)); B({0x40});               // done: RTI
    c.resize(0xD0, 0); B({0x40});                                        // IRQ: RTI
    c.resize(256, 0); memcpy(d.code, c.data(), 256); d.playUs = playUs; return true;
}

bool makeCart(const uint8_t* nsf, size_t n, int song, int region, std::vector<uint8_t>& ines, Driver& drv, std::string& err) {
    NsfInfo ni; std::vector<uint8_t> prg; uint8_t banks[8];
    if (nsf) {
        if (!nsfParse(nsf, n, ni, err)) return false;
        const uint8_t* dat = nsf + ni.dataOff; size_t dl = std::min(ni.dataLen, n - ni.dataOff);
        if (ni.banked) {
            size_t pad = (size_t)(ni.load & 0xFFF); prg.assign(pad, 0); prg.insert(prg.end(), dat, dat + dl);
            if (prg.size() > (1u << 20)) { err = "This NSF has more than 1 MB of data."; return false; }
            prg.resize((prg.size() + 4095) & ~(size_t)4095, 0); memcpy(banks, ni.banks, 8);
        } else {
            size_t off = (size_t)(ni.load - 0x8000); prg.assign(32768, 0);
            for (size_t i = 0; i < dl && off + i < 32768; i++) prg[off + i] = dat[i];
            for (int i = 0; i < 8; i++) banks[i] = (uint8_t)i;
        }
    } else {
        ni.load = ni.init = ni.play = 0x8000; prg.assign(32768, 0); prg[0] = 0x60;          // INIT and PLAY are a bare RTS
        for (int i = 0; i < 8; i++) banks[i] = (uint8_t)i;
    }
    if (song < 1 || song > ni.songs) song = ni.start;
    size_t pages = (prg.size() + 16383) / 16384; if (pages > 255) { err = "This NSF is too large."; return false; }
    prg.resize(pages * 16384, 0);
    ines.assign(16, 0); ines[0] = 'N'; ines[1] = 'E'; ines[2] = 'S'; ines[3] = 0x1A; ines[4] = (uint8_t)pages; ines[5] = 0; ines[6] = 0xF0; ines[7] = 0x10; ines[8] = 1;   // mapper 31, 8 KB PRG-RAM, CHR-RAM
    ines.insert(ines.end(), prg.begin(), prg.end());
    if (!emitDriver(drv, banks, song - 1, region, ni.init, ni.play, region ? ni.palUs : ni.ntscUs)) { err = "internal error: the NSF driver is too large"; return false; }
    return true;
}

}  // namespace nanim
