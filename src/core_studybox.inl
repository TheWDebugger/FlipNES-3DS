// Included by nes_core.cpp. Fukutake Study Box (Famicom cassette-tape learning system, 1986), "mapper 186".
//
// What is emulated (see README for the sources this is based on):
//   * the BIOS cartridge: 256 KiB banked ROM, 16 KiB + 32 KiB of banked RAM, 8 KiB CHR-RAM, four-screen nametables
//   * the cassette drive: serial command interface on $4202, 4800 bit/s tape bit stream, the 8-bit decoder with its IRQ,
//     page seeking, and the tape's audio track mixed into the console sound
// Tapes are .studybox files (NESdev "StudyBox file format"): already-decoded page data plus the mono audio track.
//
// The BIOS is not part of FlipNES and has to be supplied by the user (a 262144 byte StudyBox.bin, headerless or iNES).
namespace nes {

static const int SB_BIOS_SIZE = 262144;
static const double SB_BPS = 4800.0;                  // tape bit rate
static const int SB_RDY_DELAY = 100;                  // CPU cycles until $4202.6 follows the clock line ($4202.4)
static const int SB_DEC_DELAY = 12;                   // CPU cycles until $4201.7 falls after the decoder is disabled
static const double SB_SEEK_SPEED = 32.0;             // fast-forward / rewind speed relative to play speed
static const double SB_PREROLL_SEC = 1.0;             // the tape starts this long before the first page

struct SbPage { double lead = 0, data = 0; std::vector<u8> bytes; int leadBits = 0; };
static bool sbBiosOk = false; static std::vector<u8> sbBios;
static std::vector<SbPage> sbPages; static std::vector<float> sbAudio; static double sbRate = 44100; static int sbAudKind = -1;
static bool sbTape = false; static std::string sbTapeInfo;
static u8 sbRamA[16384]; static u8 sbNtExt[2048];
double sbVol = 0.5;                                    // tape audio level relative to full scale
static double sbOut = 0;                               // tape audio sample currently mixed into the output
static double sbSmT = 0;                               // sum of tape audio over the current output sample (audio mixer)

struct Sb {
    int rA = 0, rR = 0, ctl = 0;                       // last values written to $4200, $4201, $4202
    // serial command interface
    int cmd = 0, cmdN = 0, lastClk = 0, rdy = 0, rdyTo = 0, rdyCnt = 0;
    // tape head
    double pos = 0;                                    // head position in audio samples
    int cur = -1;                                      // index of the last page whose lead-in the head has passed (-1: before the first page)
    int bitNo = 0;                                     // next bit of page `cur` to be read
    int found = 0;                                     // $4201.6: head is on a page
    int seeking = 0; double seekLeft = 0; double seekTo = 0; int seekCur = -1, seekBit = 0;
    // decoder
    int shift = 0, shiftN = 0, dst = 0, dataReg = 0, busy = 0, busyCnt = 0, irqPend = 0;   // dst: decoder state, 0 waiting for a start bit, 1 shifting, 2 byte latched
    int64_t bytesRead = 0;
};
static Sb sb;

static inline double sbBitLen() { return sbRate / SB_BPS; }                          // audio samples per tape bit
static inline int sbTotalBits(const SbPage& g) { return g.leadBits + 9 * (int)g.bytes.size(); }
static inline double sbEnd(const SbPage& g) { return g.lead + sbTotalBits(g) * sbBitLen(); }

static int sbRegA() { return sb.rA; }
static void sbIrq() { irq = (sb.irqPend && (sb.ctl & 2)) ? 1 : 0; }
static int sbBitAt(const SbPage& g, int i) {
    if (i < g.leadBits - 1) return 0;                  // lead-in: zeros ...
    if (i == g.leadBits - 1) return 1;                 // ... ended by a single one
    int k = i - g.leadBits, by = k / 9, j = k % 9;
    if (j == 0) return 0;                              // every byte is preceded by a zero bit
    return by < (int)g.bytes.size() ? (g.bytes[by] >> (8 - j)) & 1 : 0;   // then 8 data bits, MSB first
}
// One tape bit has just been read completely (bits are delivered at the END of their cell, so after the last bit of a byte the
// BIOS has the whole following 0 start-bit cell to switch the decoder off and on again, as the hardware documentation says it must).
static void sbOnBit(int b) {
    if (!(sb.ctl & 1)) { if (b && (sb.ctl & 2)) sb.irqPend = 1; }                   // decoder off: a one bit raises the IRQ (end of the lead-in)
    else if (sb.dst == 0) { if (!b) { sb.dst = 1; sb.shiftN = 0; sb.shift = 0; sb.busy = 1; } }   // start bit
    else if (sb.dst == 1) {
        sb.shift = (sb.shift << 1 | b) & 255;
        if (++sb.shiftN == 8) { sb.dst = 2; sb.dataReg = sb.shift; sb.bytesRead++; if (sb.ctl & 2) sb.irqPend = 1; }
    }
    sbIrq();
}
static int sbPageAt(double pos) { int c = -1; for (size_t i = 0; i < sbPages.size(); i++) { if (pos >= sbPages[i].lead) c = (int)i; else break; } return c; }
static void sbPlay(double d) {                                                      // let the tape run for d audio samples
    sb.pos += d;
    while (sb.cur + 1 < (int)sbPages.size() && sb.pos >= sbPages[sb.cur + 1].lead) { sb.cur++; sb.bitNo = 0; sb.found = 1; }
    if (sb.cur >= 0) {
        const SbPage& g = sbPages[sb.cur]; int tot = sbTotalBits(g); double bl = sbBitLen();
        while (sb.bitNo < tot && sb.pos >= g.lead + (sb.bitNo + 1) * bl) { int b = sbBitAt(g, sb.bitNo); sb.bitNo++; sbOnBit(b); }
        if (sb.bitNo >= tot && sb.found) sb.found = 0;                              // the head has left the page
    }
}
static void sbCommand(int c) {
    sb.found = 0; sb.dst = 0; sb.shiftN = 0; sb.irqPend = 0; sbIrq();
    int cur = sb.cur, np = (int)sbPages.size(), target;
    if (c == 0x00) target = cur;                                                    // back to the start of the current page
    else if (c >= 0x01 && c <= 0x07) target = cur + c;                              // skip forward n pages
    else if (c >= 0x41 && c <= 0x47) target = cur - (c - 0x40);                     // skip back n pages
    else if (c == 0xFF) target = cur + 1;                                           // finish this page, go to the next one
    else return;                                                                    // not a movement command
    double to;
    if (target < 0) to = 0; else if (target >= np) to = np ? sbEnd(sbPages[np - 1]) + sbRate : 0; else to = sbPages[target].lead;
    sb.seeking = 1; sb.seekTo = to; sb.seekCur = target < 0 ? -1 : target >= np ? np - 1 : target - 1; sb.seekBit = (target >= np && np) ? sbTotalBits(sbPages[np - 1]) : 0;   // past the last page: nothing left to read
    double dist = std::fabs(to - sb.pos); sb.seekLeft = std::max(0.25 * sbRate, dist / SB_SEEK_SPEED) / sbRate;   // seconds of wall-clock time
}
static void sbTick(int c) {                                                         // called after every CPU instruction with its cycle count
    if (!sbTape) return;
    if (sb.rdyCnt > 0) { sb.rdyCnt -= c; if (sb.rdyCnt <= 0) { sb.rdy = sb.rdyTo; sb.rdyCnt = 0; } }
    if (sb.busyCnt > 0) { sb.busyCnt -= c; if (sb.busyCnt <= 0) { sb.busy = 0; sb.busyCnt = 0; } }
    double secs = c / cpuHz;
    if (sb.seeking) {
        sb.seekLeft -= secs;
        if (sb.seekLeft <= 0) { sb.seeking = 0; sb.pos = sb.seekTo; sb.cur = sb.seekCur; sb.bitNo = sb.seekBit; sb.found = 0; sbPlay(0); }
        sbOut = 0;
    } else {
        sbPlay(secs * sbRate);
        sbOut = ((sb.ctl & 4) && sb.pos >= 0 && (size_t)sb.pos < sbAudio.size()) ? sbAudio[(size_t)sb.pos] * sbVol : 0;
    }
}
static void sbReset() {
    double pos = sb.pos; int cur = sb.cur, bitNo = sb.bitNo, found = sb.found;     // the tape itself stays where it is across a reset
    sb = Sb(); memset(sbRamA, 0, sizeof sbRamA); memset(sbNtExt, 0, sizeof sbNtExt); sbOut = 0; irq = 0;
    if (sbTape) { sb.pos = pos; sb.cur = cur; sb.bitNo = bitNo; sb.found = found; sb.rdy = 0; }
}
static void sbRewind() {
    sb.pos = sbPages.empty() ? 0 : std::max(0.0, sbPages[0].lead - SB_PREROLL_SEC * sbRate); sb.cur = -1; sb.bitNo = 0; sb.found = 0; sb.seeking = 0;
    sb.cur = sbPageAt(sb.pos); sb.dst = 0; sb.shiftN = 0; sb.irqPend = 0; sbIrq();
}

// ---- CPU bus ------------------------------------------------------------------------------------------
static int sbRd(int a) {
    if (a >= 0x8000) { int o = a < 0xC000 ? (sb.rR & 15) * 16384 + (a & 0x3fff) : (a & 0x3fff); return PRG(o); }
    if (a >= 0x6000) return sram[(sb.rA >> 6 & 3) * 8192 + (a & 0x1fff)];
    if (a >= 0x5000) return sbRamA[(sb.rA & 3) * 4096 + (a & 0xfff)];
    if (a >= 0x4400) return sbRamA[a & 0xfff];
    if (a < 0x4204) {
        switch (a & 3) {
            case 0: sb.irqPend = 0; sbIrq(); return sb.dataReg;                                     // $4200: byte from the tape
            case 1: return (sb.busy ? 0x80 : 0) | (sb.found ? 0x40 : 0) | ((sb.found && sb.cur >= 0 && sb.bitNo >= sbPages[sb.cur].leadBits) ? 0x20 : 0);
            case 2: return (sbTape && sb.rdy ? 0x40 : 0);                                           // $4202: bit 6 = drive ready for the next command bit
            default: return bus;
        }
    }
    return bus;
}
static void sbWr(int a, int d) {
    if (a >= 0x8000) return;                                                                        // ROM
    if (a >= 0x6000) { sram[(sb.rA >> 6 & 3) * 8192 + (a & 0x1fff)] = (u8)d; return; }
    if (a >= 0x5000) { sbRamA[(sb.rA & 3) * 4096 + (a & 0xfff)] = (u8)d; return; }
    if (a >= 0x4400) { sbRamA[a & 0xfff] = (u8)d; return; }
    if (a < 0x4200 || a >= 0x4204) return;
    switch (a & 3) {
        case 0: sb.rA = d; break;
        case 1: sb.rR = d; break;
        case 2: {
            int old = sb.ctl; sb.ctl = d;
            if ((old ^ d) & 1) { sb.irqPend = 0; sb.dst = 0; sb.shiftN = 0; if (d & 1) sb.busy = 1; else sb.busyCnt = SB_DEC_DELAY; }   // the decoder was switched on or off
            if (!(d & 2)) sb.irqPend = 0;
            sbIrq();
            if (sbTape) {
                int clk = d >> 4 & 1, lk = sb.lastClk; sb.lastClk = clk;
                if (clk != (sb.rdyCnt ? sb.rdyTo : sb.rdy)) { sb.rdyTo = clk; sb.rdyCnt = SB_RDY_DELAY; }   // $4202.6 follows the clock line after a short delay
                if (!(d & 0x20) && (old & 0x20)) { sb.cmd = 0; sb.cmdN = 0; sb.dst = 0; sb.shiftN = 0; }                // pulse low on $4202.5: reset the drive controller
                else if (lk && !clk && (d & 0x20)) {                                                         // falling clock edge: take the data bit ($4202.7)
                    sb.cmd = (sb.cmd << 1 | (d >> 7 & 1)) & 255;
                    if (++sb.cmdN == 8) { sb.cmdN = 0; sbCommand(sb.cmd); }
                }
            }
            break;
        }
    }
}

// ---- loading ------------------------------------------------------------------------------------------
bool isStudyBoxTape(const uint8_t* d, size_t n) { return n >= 12 && d[0] == 'S' && d[1] == 'T' && d[2] == 'B' && d[3] == 'X'; }
bool isStudyBoxBios(const uint8_t* d, size_t n) {
    if (n == (size_t)SB_BIOS_SIZE) return true;                                      // headerless StudyBox.bin
    // iNES-wrapped BIOS: must say mapper 186, because an ordinary 256 KB CHR-RAM game has exactly the same size
    return n == (size_t)SB_BIOS_SIZE + 16 && d[0] == 'N' && d[1] == 'E' && d[2] == 'S' && d[3] == 26 && (d[6] >> 4 | (d[7] & 0xf0)) == 186;
}
bool sbHasBios() { return sbBiosOk; }
static u32 sbLe32(const u8* p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

// Minimal WAV reader: PCM 8/16/24/32 bit and 32-bit float, any channel count (mixed down to mono).
static bool sbDecodeWav(const u8* d, size_t n, std::vector<float>& out, double& rate) {
    if (n < 44 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return false;
    size_t p = 12; int fmt = 0, ch = 0, bits = 0; rate = 0; const u8* data = nullptr; size_t dlen = 0;
    while (p + 8 <= n) {
        u32 len = sbLe32(d + p + 4); const u8* b = d + p + 8; size_t avail = std::min<size_t>(len, n - p - 8);
        if (!memcmp(d + p, "fmt ", 4) && avail >= 16) { fmt = b[0] | b[1] << 8; ch = b[2] | b[3] << 8; rate = sbLe32(b + 4); bits = b[14] | b[15] << 8; if (fmt == 0xFFFE && avail >= 26) fmt = b[24] | b[25] << 8; }
        else if (!memcmp(d + p, "data", 4)) { data = b; dlen = avail; break; }
        p += 8 + (size_t)len + (len & 1);
    }
    if (!data || ch < 1 || rate < 4000 || rate > 400000 || !((fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32))) return false;
    size_t bps = bits / 8, frames = dlen / (bps * ch); out.resize(frames);
    for (size_t i = 0; i < frames; i++) {
        double s = 0;
        for (int c = 0; c < ch; c++) {
            const u8* q = data + (i * ch + c) * bps; double v;
            if (fmt == 3) { float f; memcpy(&f, q, 4); v = f; }
            else if (bits == 8) v = (q[0] - 128) / 128.0;
            else if (bits == 16) v = (int16_t)(q[0] | q[1] << 8) / 32768.0;
            else if (bits == 24) v = (int32_t)(q[0] << 8 | q[1] << 16 | (u32)q[2] << 24) / 2147483648.0;
            else v = (int32_t)sbLe32(q) / 2147483648.0;
            s += v;
        }
        out[i] = (float)(s / ch);
    }
    return true;
}

// Minimal FLAC decoder (all subframe types, any channel assignment, 4-32 bit), mixed down to mono. CRCs are not checked.
struct SbBits {
    const u8* d; size_t n, pos = 0;                                                     // pos in bits
    bool bad = false;
    u32 get(int k) { u32 v = 0; while (k > 0) { if (pos >> 3 >= n) { bad = true; return 0; } int have = 8 - (int)(pos & 7), t = std::min(have, k); v = (v << t) | ((d[pos >> 3] >> (have - t)) & ((1 << t) - 1)); pos += t; k -= t; } return v; }
    int64_t sgn(int k) { if (k <= 0) return 0; int64_t v; if (k > 32) { uint64_t hi = get(k - 32), lo = get(32); v = (int64_t)(hi << 32 | lo); } else v = (int64_t)get(k); if (v >> (k - 1) & 1) v -= (int64_t)1 << k; return v; }
    u32 unary() { u32 q = 0; while (!bad && get(1) == 0) q++; return q; }
    void align() { pos = (pos + 7) & ~(size_t)7; }
};
static bool sbFlacResidual(SbBits& b, std::vector<int64_t>& out, int order, int bsz) {
    int method = (int)b.get(2); if (method > 1) return false;
    int po = (int)b.get(4), pbits = method ? 5 : 4, esc = method ? 31 : 15, parts = 1 << po;
    if (bsz % parts || (bsz >> po) < order) return false;
    int idx = order;
    for (int p = 0; p < parts; p++) {
        int cnt = (bsz >> po) - (p == 0 ? order : 0), par = (int)b.get(pbits);
        if (par == esc) { int nb = (int)b.get(5); for (int i = 0; i < cnt; i++) out[idx++] = nb ? b.sgn(nb) : 0; }
        else for (int i = 0; i < cnt; i++) { u32 q = b.unary(); uint64_t u = ((uint64_t)q << par) | (par ? b.get(par) : 0); out[idx++] = (int64_t)(u >> 1) ^ -(int64_t)(u & 1); }
        if (b.bad) return false;
    }
    return true;
}
static bool sbFlacSub(SbBits& b, std::vector<int64_t>& x, int bsz, int bps) {
    if (b.get(1)) return false;
    int type = (int)b.get(6), wasted = 0;
    if (b.get(1)) { wasted = 1; while (!b.bad && b.get(1) == 0) wasted++; }
    bps -= wasted; if (bps < 1 || bps > 33) return false;
    x.assign(bsz, 0);
    if (type == 0) { int64_t v = b.sgn(bps); for (int i = 0; i < bsz; i++) x[i] = v; }
    else if (type == 1) { for (int i = 0; i < bsz; i++) x[i] = b.sgn(bps); }
    else if (type >= 8 && type <= 12) {
        int o = type - 8; if (o > bsz) return false; for (int i = 0; i < o; i++) x[i] = b.sgn(bps);
        if (!sbFlacResidual(b, x, o, bsz)) return false;
        static const int C[5][4] = {{0}, {1}, {2, -1}, {3, -3, 1}, {4, -6, 4, -1}};
        // residuals were stored into x[o..]; add the prediction in place
        for (int i = o; i < bsz; i++) { int64_t pr = 0; for (int k = 0; k < o; k++) pr += (int64_t)C[o][k] * x[i - 1 - k]; x[i] += pr; }
    }
    else if (type >= 32) {
        int o = (type & 31) + 1; if (o > bsz) return false; for (int i = 0; i < o; i++) x[i] = b.sgn(bps);
        int prec = (int)b.get(4) + 1; if (prec == 16) return false; int shift = (int)b.sgn(5); if (shift < 0) return false;
        std::vector<int64_t> co(o); for (int i = 0; i < o; i++) co[i] = b.sgn(prec);
        if (!sbFlacResidual(b, x, o, bsz)) return false;
        for (int i = o; i < bsz; i++) { int64_t pr = 0; for (int k = 0; k < o; k++) pr += co[k] * x[i - 1 - k]; x[i] += pr >> shift; }
    }
    else return false;
    if (wasted) for (auto& v : x) v *= (int64_t)1 << wasted;
    return !b.bad;
}
static bool sbDecodeFlac(const u8* d, size_t n, std::vector<float>& out, double& rate) {
    if (n < 42 || memcmp(d, "fLaC", 4)) return false;
    size_t p = 4; int sbps = 16; bool last = false, gotInfo = false;
    while (!last && p + 4 <= n) {
        last = d[p] >> 7; int ty = d[p] & 127; size_t len = d[p + 1] << 16 | d[p + 2] << 8 | d[p + 3]; p += 4; if (p + len > n) return false;
        if (ty == 0 && len >= 34) { rate = d[p + 10] << 12 | d[p + 11] << 4 | d[p + 12] >> 4; sbps = ((d[p + 12] & 1) << 4 | d[p + 13] >> 4) + 1; gotInfo = true; }
        p += len;
    }
    if (!gotInfo || rate < 4000) return false;
    SbBits b{d, n}; b.pos = p * 8; out.clear(); std::vector<std::vector<int64_t>> ch;
    while (b.pos / 8 + 6 < n) {
        b.align(); size_t start = b.pos;
        if (b.get(14) != 0x3FFE) { b.pos = start + 8; continue; }                           // resync
        b.get(1); b.get(1);
        int bsc = (int)b.get(4), rc = (int)b.get(4), ca = (int)b.get(4), sc = (int)b.get(3); b.get(1);
        int first = (int)b.get(8); int extra = first >= 0xFC ? 5 : first >= 0xF8 ? 4 : first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0; b.get(extra * 8);   // UTF-8 frame/sample number
        int bsz = bsc == 1 ? 192 : bsc >= 2 && bsc <= 5 ? 576 << (bsc - 2) : bsc == 6 ? (int)b.get(8) + 1 : bsc == 7 ? (int)b.get(16) + 1 : bsc >= 8 ? 256 << (bsc - 8) : 0;
        if (rc == 12) b.get(8); else if (rc == 13 || rc == 14) b.get(16);
        b.get(8);                                                                           // header CRC
        static const int SZ[8] = {0, 8, 12, 0, 16, 20, 24, 32}; int bps = sc ? SZ[sc] : sbps;
        int nch = ca < 8 ? ca + 1 : 2; if (!bsz || !bps || b.bad) { b.pos = start + 8; continue; }
        ch.assign(nch, {}); bool ok = true;
        for (int c = 0; c < nch && ok; c++) { int eb = bps + ((ca == 8 && c == 1) || (ca == 9 && c == 0) || (ca == 10 && c == 1) ? 1 : 0); ok = sbFlacSub(b, ch[c], bsz, eb); }
        if (!ok) { b.pos = start + 8; continue; }
        b.align(); b.get(16);                                                               // frame CRC
        if (ca == 8) for (int i = 0; i < bsz; i++) ch[1][i] = ch[0][i] - ch[1][i];
        else if (ca == 9) for (int i = 0; i < bsz; i++) ch[0][i] = ch[0][i] + ch[1][i];
        else if (ca == 10) for (int i = 0; i < bsz; i++) { int64_t m = ch[0][i], s = ch[1][i]; m = m * 2 + (s & 1); ch[0][i] = (m + s) >> 1; ch[1][i] = (m - s) >> 1; }
        double sc_ = 1.0 / (double)((int64_t)1 << (bps - 1));
        for (int i = 0; i < bsz; i++) { double s = 0; for (int c = 0; c < nch; c++) s += (double)ch[c][i]; out.push_back((float)(s / nch * sc_)); }
    }
    return !out.empty();
}
// Sample rate of an audio file we cannot decode (so that the page offsets in a .studybox still line up with the bit timing).
static double sbSniffRate(int kind, const u8* d, size_t n) {
    if (kind == 1 && n >= 22 && !memcmp(d, "fLaC", 4)) return d[18] << 12 | d[19] << 4 | d[20] >> 4;
    if (kind == 2) { for (size_t i = 0; i + 16 < n && i < 4096; i++) if (d[i] == 1 && !memcmp(d + i + 1, "vorbis", 6)) return sbLe32(d + i + 12); }
    if (kind == 3) {
        size_t p = 0; if (n > 10 && !memcmp(d, "ID3", 3)) p = 10 + ((d[6] & 127) << 21 | (d[7] & 127) << 14 | (d[8] & 127) << 7 | (d[9] & 127));
        for (; p + 4 < n && p < (1 << 20); p++) if (d[p] == 0xFF && (d[p + 1] & 0xE0) == 0xE0) {
            int ver = d[p + 1] >> 3 & 3, ri = d[p + 2] >> 2 & 3; static const int R1[3] = {44100, 48000, 32000};
            if (ver == 1 || ri == 3 || (d[p + 1] >> 1 & 3) == 0) continue;
            return ver == 3 ? R1[ri] : ver == 2 ? R1[ri] / 2 : R1[ri] / 4;
        }
    }
    return 0;
}
static bool sbParseTape(const u8* d, size_t n, std::string& err) {
    if (n < 12 || !isStudyBoxTape(d, n)) { err = "That is not a .studybox tape (no STBX header)."; return false; }
    size_t p = 8 + sbLe32(d + 4) + 0; if (sbLe32(d + 4) < 4 || p > n) { err = "The .studybox header is damaged."; return false; }
    std::vector<SbPage> pages; std::vector<float> aud; double rate = 44100; int kind = -1; bool haveAudio = false; std::string note;
    std::vector<std::pair<u32, u32>> offs;
    while (p + 8 <= n) {
        u32 len = sbLe32(d + p + 4); if (p + 8 + (size_t)len > n) { err = "The .studybox file is truncated."; return false; }
        const u8* b = d + p + 8;
        if (!memcmp(d + p, "PAGE", 4)) {
            if (len < 8) { err = "A page in the .studybox file is damaged."; return false; }
            SbPage g; g.lead = sbLe32(b); g.data = sbLe32(b + 4); g.bytes.assign(b + 8, b + len); pages.push_back(std::move(g));
        } else if (!memcmp(d + p, "AUDI", 4) && len >= 4) {
            kind = (int)sbLe32(b); haveAudio = true;
            if (kind == 0) { if (!sbDecodeWav(b + 4, len - 4, aud, rate)) { err = "The tape's audio track is a WAV file this build cannot read (supported: PCM 8/16/24/32-bit or float)."; return false; } }
            else if (kind == 1 && sbDecodeFlac(b + 4, len - 4, aud, rate)) { }
            else {
                double r = sbSniffRate(kind, b + 4, len - 4); if (r >= 4000) rate = r;
                note = std::string("The tape's audio track is ") + (kind == 1 ? "FLAC (could not be decoded)" : kind == 2 ? "Ogg Vorbis" : kind == 3 ? "MP3" : "in an unknown format") + ", which FlipNES cannot play; the lessons run without the sound. Re-save the tape with a WAV or FLAC audio track to hear it.";
            }
        }
        p += 8 + (size_t)len;
    }
    if (pages.empty()) { err = "This .studybox file contains no pages."; return false; }
    if (!haveAudio) rate = 44100;
    for (auto& g : pages) { int lb = (int)std::lround((g.data - g.lead) / (rate / SB_BPS)); g.leadBits = std::max(2, lb); }
    for (size_t i = 1; i < pages.size(); i++) if (pages[i].lead <= pages[i - 1].lead) { err = "The pages in the .studybox file are out of order."; return false; }
    sbPages.swap(pages); sbAudio.swap(aud); sbRate = rate; sbAudKind = kind;
    sbTapeInfo = std::to_string(sbPages.size()) + " pages" + (note.empty() ? "" : ". " + note);
    return true;
}
void sbSetBios(const uint8_t* d, size_t n, std::string& info) {
    if (n == (size_t)SB_BIOS_SIZE + 16) { d += 16; n -= 16; }
    sbBios.assign(d, d + n); sbBiosOk = true; info = "Study Box BIOS loaded.";
}
static bool sbLoadTapeImpl(const u8* d, size_t len, std::string& err) {
    if (!sbBiosOk) { err = "This is a Study Box tape. Load the Study Box BIOS first (File > Load Study Box BIOS, a 256 KB StudyBox.bin). The tape starts as soon as the BIOS is loaded."; return false; }
    if (!sbParseTape(d, len, err)) return false;
    prg = sbBios; chr.assign(8192, 0); chrRam = true; mapper = 186; vert = 1; hasRam = 0; romBytes.clear(); sram.assign(32768, 0); sub63 = 0; hasBattery = false;
    memset(sbRamA, 0, sizeof sbRamA); memset(sbNtExt, 0, sizeof sbNtExt);
    sbTape = true; sb = Sb(); sbRewind(); sbOut = 0;
    romId = "stb" + hex32(fnv32(sbBios.data(), sbBios.size())) + hex32(fnv32(d, std::min<size_t>(len, 1 << 16)));
    return true;
}
bool sbIsActive() { return mapper == 186; }
int sbPageCount() { return (int)sbPages.size(); }
std::string sbInfo() { return sbTapeInfo; }
void sbRewindTape() { if (mapper == 186) sbRewind(); }
void sbSeekPage(int page) { if (mapper != 186 || page < 0 || page >= (int)sbPages.size()) return; sb.seeking = 1; sb.seekTo = sbPages[page].lead; sb.seekCur = page - 1; sb.seekBit = 0; sb.seekLeft = 0.25; sb.found = 0; }
StudyBoxStatus sbStatus() {
    StudyBoxStatus s; s.active = mapper == 186; if (!s.active) return s;
    s.pages = (int)sbPages.size(); s.page = sb.cur; s.seeking = sb.seeking != 0; s.audio = (sb.ctl & 4) != 0; s.found = sb.found != 0;
    s.seconds = sb.pos / sbRate; s.totalSeconds = sbPages.empty() ? 0 : sbEnd(sbPages.back()) / sbRate; s.bytesRead = sb.bytesRead;
    return s;
}
void sbSetVolume(double v) { sbVol = v; }

} // namespace nes
