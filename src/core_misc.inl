// Included by nes_core.cpp. Reset, frame loop, loaders, cheats, movies and save states.
namespace nes {

static void setRegionImpl(int r) {
    reg = r ? 1 : 0; bool pal = reg == 1;
    SL = pal ? 312 : 262; CPL = pal ? 341 / 3.2 : 341.0 / 3; DOT = pal ? 3.2 : 3; EDT = pal ? 81 : 86; FT = pal ? 19.997 : 16.64; cpuHz = pal ? 1662607 : 1789773; epR = EP_FS / cpuHz;
    if (pal) { F0 = 8313; F1 = 16627; F2 = 24939; F3 = 33253; F4 = 41565; } else { F0 = 7457; F1 = 14913; F2 = 22371; F3 = 29829; F4 = 37281; }
    NP_ = pal ? NPP : NPN; DR_ = pal ? DRP : DRN;
    N.per = NP_[N.pi & 15]; D.rate = DR_[D.ri & 15];
    if (outRate > 0) cps = cpuHz / outRate;
    audioClear();
}
void setRegion(int r) { setRegionImpl(r); if (hooks.audio) hooks.audio(nullptr, -1); }

static void reset_(bool clearSram) {
    panic_(); apuInit(); midiInit_(); epSeen = 0; epReset(); epUpd(); epAc = 0; epM = 0; epN = 0; eLast = 0;
    memset(ram, 0, sizeof ram); memset(vram, 0, sizeof vram); memcpy(pram, PWR_PAL, 32); memset(oam, 0, sizeof oam);
    if (clearSram) std::fill(sram.begin(), sram.end(), 0);
    pRstUntil = cyc + RSTC();
    A = X = Y = 0; sp = 0xfd; p = 0x24; nmi = 0; ctrl = mask = vbl = s0 = ovf = v = t = fx = w = oa = buf = 0; debt = 0; stall = 0; pdot = 0;
    vSetD = vClrD = nSet = nOc = sfD = 0; oddF = 0; deReset(); intClr();
    prgB = chrB = 0; { int r_[8] = {0, 2, 4, 5, 6, 7, 0, 1}; memcpy(R, r_, sizeof R); } bsel = mlat = mcnt = mrel = men = irq = 0; cpro = 0; one = -1;
    if (mapper == 1) m1reset();
    if (mapper == 63) { m63w(0x8000); m63n = m63ob = 0; }
    if (mapper == 90) jyReset();
    if (mapper == 5) m5Reset();
    if (mapper == 20) fdsReset();
    if (mapper == 186) sbReset();
    if (gm) gReset();
    if (vsOn) vsReset();
    pc = rd16(0xfffc); intClr();
}
void hardReset() { movieStop(true); if (animOn) animTimeReset(); reset_(!hasBattery); }
void softReset() {
    movieStop(true); if (animOn) animTimeReset();
    panic_(); apuW(0x4015, 0); apuW(0x4017, (fDly ? fNew : fm) << 7 | fInh << 6); ctrl = mask = 0; mk = 0; mkP = -1; vP = -1; w = 0; fx = 0; t = 0; buf = 0; pRstUntil = cyc + RSTC();
    sp = sp - 3 & 255; p |= 4; nmi = 0; stall = 0; dmcReq = dmcDly = 0; if (gm) gSoftReset(); pc = rd16(0xfffc); intClr();
}
static void softResetKeepMovie() {   // used by movie reset commands
    panic_(); apuW(0x4015, 0); apuW(0x4017, (fDly ? fNew : fm) << 7 | fInh << 6); ctrl = mask = 0; mk = 0; mkP = -1; vP = -1; w = 0; fx = 0; t = 0; buf = 0; pRstUntil = cyc + RSTC();
    sp = sp - 3 & 255; p |= 4; nmi = 0; stall = 0; dmcReq = dmcDly = 0; if (gm) gSoftReset(); pc = rd16(0xfffc); intClr();
}

void runFrame() {
    if (animOn) animPre();
    for (int sl = 0; sl < SL; sl++) {
        pdot = sl * 341 - debt * DOT; evNext = sl * 341 + 65; rstNext = sl * 341 + 257;
        if (sl == 0) { if (tas) tas->armed = 1; vSetD = vClrD = nSet = sfD = 0; if (!chtRam.empty()) chtPoke(); oddF ^= 1; ey = ex = 0; vsTick(); }
        else if (sl == 241) { tasTick(); if (!chtRam.empty()) chtPoke(); }
        if (mapper == 4 || gLine) mmcAt = (sl < 240 || sl == SL - 1) ? sl * 341 + 260 : -1;
        else if (mapper == 5) m5Line(sl);
        else if (mapper == 90 && (mask & 24) && (sl < 240 || sl == SL - 1)) { if (jy.src == 1) jyClkN((ctrl & 16 ? 34 : 0) + (((ctrl & 32) || (ctrl & 8)) ? 8 : 0)); else if (jy.src == 2) jyClkN(170); }
        debt += CPL;
        while (debt > 0) {
            inS = true; tkd = dmaCy = 0; int c1 = step(), sd = stall; stall = 0; inS = false; int c0 = c1 + sd; (void)c0;
            while (tkd < c1 + dmaCy) { atick(); tkd++; if (dmcReq) dmcDma(); }
            if (sd) { int kN = icN, kI = icI; for (int i = sd > 8 ? 1 : sd; i > 0; i--) oamDmaRun(); icN = kN; icI = kI; }
            int c = tkd; debt -= c; if (jyCpu) jyClkN(c); if (mapper == 20) fdsTick(c); else if (mapper == 186) sbTick(c);
        }
        ppuRun((sl + 1) * 341);
    }
    for (int i = 0; i < 8; i++) if (pa[i] < 60 && ++pa[i] > 40) pb &= ~(1 << i);
    if (animOn) animPost();
    apuFrame(); aflush();
}
uint32_t backdropColor() { int i = pram[0] & 63; if (mask & 1) i &= 0x30; return pcol(i | (mask >> 5 & 7) << 6); }
int frameParity() { return oddF ? 1 : 0; }
void repaintFromIndices() { for (int i = 0; i < 61440; i++) fb[i] = pcol(pxi[i]); }

// ---- palettes -------------------------------------------------------------------------------------------
static u32 pk(u32 n) { return 0xFF000000u | (n & 255) << 16 | (n >> 8 & 255) << 8 | n >> 16; }
void setPaletteRGB(const uint32_t rgb[64]) { for (int i = 0; i < 64; i++) PAL[i] = pk(rgb[i]); }
size_t palPresetCount() { return sizeof(PAL_PRESETS) / sizeof(PAL_PRESETS[0]); }
void palPresetInfo(size_t i, const char** group, const char** id, const char** name) { *group = PAL_PRESETS[i].group; *id = PAL_PRESETS[i].id; *name = PAL_PRESETS[i].name; }
static void ntscPal(int tint, int hue, uint32_t o[64]) {
    static const int cols[16] = {0, 24, 21, 18, 15, 12, 9, 6, 3, 0, 33, 30, 27, 0, 0, 0}; static const double br1[4] = {6, 9, 12, 12}, br2[4] = {.29, .45, .73, .9}, br3[4] = {0, .24, .47, .77};
    auto c = [](double vv) { double t_ = std::trunc(vv * 256); return (uint32_t)std::max(0.0, std::min(255.0, t_)); };
    for (int x = 0; x < 4; x++) for (int z = 0; z < 16; z++) {
        double s = tint / 128.0, l = br2[x]; if (z == 0) { s = 0; l = br1[x] / 12; } if (z >= 13) { s = l = 0; if (z == 13) l = br3[x]; }
        double th = M_PI * ((cols[z] * 10 + hue / 2.0 + 300) / 180), sn = std::sin(th), cs = std::cos(th);
        o[x * 16 + z] = c(l + s * sn) << 16 | c(l - 27.0 / 53 * s * sn + 10.0 / 53 * s * cs) << 8 | c(l - s * cs);
    }
}
bool palPresetRGB(const char* id, int tint, int hue, uint32_t o[64]) {
    if (!strcmp(id, "orig")) { for (int i = 0; i < 64; i++) { u32 q = FLIPNES_ORIG_PAL[i]; o[i] = q; } return true; }
    if (!strcmp(id, "ntsc")) { ntscPal(tint, hue, o); return true; }
    for (auto& pr : PAL_PRESETS) if (!strcmp(pr.id, id) && strlen(pr.hex) == 384) { for (int i = 0; i < 64; i++) o[i] = (uint32_t)strtoul(std::string(pr.hex + i * 6, 6).c_str(), nullptr, 16); return true; }
    return false;
}
bool palPresetApply(const char* id, int tint, int hue) { uint32_t o[64]; if (!palPresetRGB(id, tint, hue, o)) return false; setPaletteRGB(o); return true; }
const unsigned* captureCardPalette() { return CAP_PAL; }

// ---- ROM loading ----------------------------------------------------------------------------------------
bool loadRom(const uint8_t* d, size_t n, std::string& err) {
    if (nanim::isNesAnim(d, n)) return animLoadImpl(d, n, err);
    bool wasOn = animOn, wasDrv = nsfDrv; animClear();       // a game or disk is about to replace an animation (the NSF driver must not answer its reset vector)
    bool ok = loadRomImpl(d, n, err);
    if (!ok) { animOn = wasOn; nsfDrv = wasDrv; }
    return ok;
}
static bool loadRomImpl(const uint8_t* d, size_t n, std::string& err) {
    if (n < 4) { err = "That file is too small."; return false; }
    if (isFdsDisk(d, n)) {
        epHdr = 0; if (!fdsLoadImpl(d, n, err)) return false;
        gClear();
        movieStop(true); reset_(true); running = true; paused = false; return true;
    }
    if (isFdsBios(d, n)) { std::string info; fdsSetBios(d, n, fdsPatchOn, info); err = info; return false; }
    if (isStudyBoxTape(d, n)) {
        epHdr = 0; if (!sbLoadTapeImpl(d, n, err)) return false;
        gClear();
        movieStop(true); reset_(true); running = true; paused = false; return true;
    }
    if (isStudyBoxBios(d, n)) { std::string info; sbSetBios(d, n, info); err = info; return false; }
    if (n < 16 || d[0] != 78 || d[1] != 69 || d[2] != 83 || d[3] != 26) { err = "That file is not a valid iNES (.nes) ROM."; return false; }
    bool n2 = (d[7] & 12) == 8; int pbk = d[4] | (n2 && (d[9] & 15) != 15 ? (d[9] & 15) << 8 : 0), cb = d[5], mp = d[6] >> 4 | (d[7] & 0xf0) | (n2 ? (d[8] & 15) << 8 : 0);
    gInitSup(); gOrig = mp; if ((d[7] & 3) == 1 && mp == 0) mp = 99; if (mp == 155) mp = 1; else if (mp == 35 || mp == 209 || mp == 211) mp = 90; else if (mp == 213) mp = 58; else if (mp == 151) mp = 75; else if (mp == 27 || mp == 183 || mp == 252 || mp == 253) mp = 23;   // 155 = MMC1A, 35/209/211 = J.Y. Company variants   // Vs. System boards without a daughterboard are listed as NROM (mapper 0): run them as 99
    if (mp == 186) { err = "This is the Study Box BIOS cartridge, which is useless on its own. Use File > Load Study Box BIOS, then open a .studybox tape."; return false; }
    bool gok = mp < 256 && gSup[mp];
    if (!(mp == 0 || mp == 1 || mp == 2 || mp == 3 || mp == 4 || mp == 5 || mp == 63 || mp == 90 || gok)) { err = "Mapper " + std::to_string(mp) + " is not supported (see README: supported mappers)."; return false; }
    if (n2 && (d[7] & 3) == 1 && ((d[13] >> 4) == 5 || (d[13] >> 4) == 6)) { err = "This is a Vs. DualSystem game (it needs two consoles and two screens), which is not supported."; return false; }
    size_t off = 16 + (d[6] & 4 ? 512 : 0);
    auto slice = [&](size_t a, size_t len) { std::vector<u8> r; if (a < n) r.assign(d + a, d + std::min(n, a + len)); return r; };
    prg = slice(off, (size_t)pbk * 16384); off += (size_t)pbk * 16384;
    romBytes.assign(d, d + n); romPrgOff = 16 + (d[6] & 4 ? 512 : 0); romChrOff = (int)off;
    chrRam = !cb || mp == 63; if (cb && mp != 63) chr = slice(off, (size_t)cb * 8192); else chr.assign(8192, 0);
    mapper = mp; sram.assign(mp == 5 ? 65536 : 8192, 0); sub63 = n2 ? d[8] >> 4 : 0; vert = d[6] & 1;
    hasRam = (mp == 63 || d[8] > 0 || (d[6] & 2) > 0 || mp == 4 || mp == 1) ? 1 : 0; hasBattery = (d[6] & 2) != 0;
    epHdr = (n2 && (d[7] & 3) == 3 && (d[13] & 15) == 4) ? 1 : 0;
    romId = hex32(fnv32(prg.data(), prg.size())) + (chrRam ? std::string("r") : hex32(fnv32(chr.data(), chr.size())));
    if (n2 && (d[12] & 3) == 1 && !reg) setRegionImpl(1);
    if (gok) gSetup(d, n2, mp); else gClear();
    if (!vsSetup(d, n2, err)) return false;
    if (vsOn && !gm) { hasRam = 1; if (sram.size() < 8192) sram.assign(8192, 0); }
    romId = hex32(fnv32(prg.data(), prg.size())) + (chrRam ? std::string("r") : hex32(fnv32(chr.data(), chr.size())));
    movieStop(true); reset_(true); running = true; paused = false;
    vsProbe();
    return true;
}
std::vector<uint8_t> romFileBytes() { return romBytes; }
std::vector<uint8_t> buildRomWithEdits() {
    std::vector<u8> o = romBytes; if (o.empty()) return o;
    if (romPrgOff + prg.size() <= o.size()) memcpy(&o[romPrgOff], prg.data(), prg.size());
    if (!chrRam && (size_t)romChrOff + chr.size() <= o.size()) memcpy(&o[romChrOff], chr.data(), chr.size());
    return o;
}

// ---- cheats ---------------------------------------------------------------------------------------------
bool cheatParse(const std::string& line, Cheat& out, std::string& err) {
    static const std::regex HEXRE("^([0-9a-fA-F]{4})(?:\\?([0-9a-fA-F]{2}))?[:=\\s]\\s*([0-9a-fA-F]{2})(?:\\?([0-9a-fA-F]{2}))?(?=\\s|$)");
    std::smatch m; char tmp[96];
    if (std::regex_search(line, m, HEXRE)) {
        int a = (int)strtol(m[1].str().c_str(), nullptr, 16), vv = (int)strtol(m[3].str().c_str(), nullptr, 16);
        if (m[2].matched && m[4].matched) { err = "a hex code can have only one compare value"; return false; }
        int c = m[2].matched ? (int)strtol(m[2].str().c_str(), nullptr, 16) : m[4].matched ? (int)strtol(m[4].str().c_str(), nullptr, 16) : -1;
        if (!(a < 0x2000 || a >= 0x6000)) { snprintf(tmp, sizeof tmp, "$%04X is not RAM ($0000-$1FFF), save RAM ($6000-$7FFF) or ROM ($8000-$FFFF)", a); err = tmp; return false; }
        out.kind = 1; out.a = a; out.v = vv; out.c = c; size_t len = m[0].length(); out.text = line.substr(0, len);
        size_t s = len; while (s < line.size() && isspace((unsigned char)line[s])) s++; out.name = line.substr(s);
        for (auto& ch_ : out.text) ch_ = (char)toupper((unsigned char)ch_);
        return true;
    }
    size_t k = 0; while (k < line.size() && (isalpha((unsigned char)line[k]) || line[k] == '-')) k++;
    std::string w_; for (size_t i = 0; i < k; i++) if (line[i] != '-') w_ += (char)toupper((unsigned char)line[i]);
    if (w_.empty() || (w_.size() != 6 && w_.size() != 8)) { err = "not a Game Genie code (6 or 8 letters) or a hex code (AAAA:VV)"; return false; }
    static const char* GG = "APZLGITYEOXUKSVN"; int nn[8];
    for (size_t i = 0; i < w_.size(); i++) { const char* q = strchr(GG, w_[i]); if (!q) { err = std::string("\"") + w_[i] + "\" is not a Game Genie letter. They are A P Z L G I T Y E O X U K S V N"; return false; } nn[i] = (int)(q - GG); }
    int a = 0x8000 | (nn[3] & 7) << 12 | (nn[5] & 7) << 8 | (nn[4] & 8) << 8 | (nn[2] & 7) << 4 | (nn[1] & 8) << 4 | (nn[4] & 7) | (nn[3] & 8);
    out.kind = 0; out.a = a;
    if (w_.size() == 6) { out.v = (nn[1] & 7) << 4 | (nn[0] & 8) << 4 | (nn[0] & 7) | (nn[5] & 8); out.c = -1; }
    else { out.v = (nn[1] & 7) << 4 | (nn[0] & 8) << 4 | (nn[0] & 7) | (nn[7] & 8); out.c = (nn[7] & 7) << 4 | (nn[6] & 8) << 4 | (nn[6] & 7) | (nn[5] & 8); }
    out.text = line.substr(0, k); size_t s = k; while (s < line.size() && isspace((unsigned char)line[s])) s++; out.name = line.substr(s);
    for (auto& ch_ : out.text) ch_ = (char)toupper((unsigned char)ch_);
    return true;
}
void cheatsApply(const std::vector<Cheat>& list) {
    for (int i = 0; i < 32768; i++) { chtV[i] = -1; chtC[i] = -1; } chtRam.clear(); chtN = 0;
    for (auto& c : list) { if (!c.on) continue; if (c.a >= 0x8000) { chtV[c.a - 0x8000] = (int16_t)c.v; chtC[c.a - 0x8000] = (int16_t)c.c; chtN++; } else chtRam.push_back({c.a, c.v, c.c}); }
}

// ---- movies ---------------------------------------------------------------------------------------------
static int tasPad(const std::string& s) { int vv = 0; for (char c : s) switch (c) { case 'R': vv |= 128; break; case 'L': vv |= 64; break; case 'D': vv |= 32; break; case 'U': vv |= 16; break; case 'T': vv |= 8; break; case 'S': vv |= 4; break; case 'B': vv |= 2; break; case 'A': vv |= 1; } return vv; }
static std::vector<std::string> splitLines(const std::string& s) { std::vector<std::string> r; size_t i = 0; while (i <= s.size()) { size_t j = s.find('\n', i); if (j == std::string::npos) j = s.size(); std::string l = s.substr(i, j - i); if (!l.empty() && l.back() == '\r') l.pop_back(); r.push_back(l); i = j + 1; } return r; }
static std::vector<std::string> splitBar(const std::string& s) { std::vector<std::string> r; size_t i = 0; while (true) { size_t j = s.find('|', i); if (j == std::string::npos) { r.push_back(s.substr(i)); break; } r.push_back(s.substr(i, j - i)); i = j + 1; } return r; }
bool movieParseText(const std::string& txt, const std::string& fmt, Movie& m, std::string& err) {
    std::map<std::string, std::string> hd; m = Movie(); m.fmt = fmt;
    for (auto& raw : splitLines(txt)) {
        if (!raw.empty() && raw[0] == '|') {
            auto g = splitBar(raw); g.erase(g.begin()); size_t k = 0; int cmd = 0;
            if (!g.empty() && !g[0].empty() && std::all_of(g[0].begin(), g[0].end(), ::isdigit)) { cmd = atoi(g[0].c_str()); k = 1; }
            m.cmd.push_back((u8)cmd); m.p1.push_back((u8)tasPad(k < g.size() ? g[k] : "")); m.p2.push_back((u8)tasPad(k + 1 < g.size() ? g[k + 1] : ""));
        } else { size_t sp_ = raw.find_first_of(" \t"); if (sp_ != std::string::npos && sp_ > 0) { size_t q = sp_; while (q < raw.size() && isspace((unsigned char)raw[q])) q++; std::string val = raw.substr(q); while (!val.empty() && isspace((unsigned char)val.back())) val.pop_back(); hd[raw.substr(0, sp_)] = val; } }
    }
    if (hd.count("binary") && hd["binary"] == "1") { err = "this movie stores its input as binary, which is not supported. In FCEUX, save it as a text FM2."; return false; }
    if (hd.count("savestate")) { err = "this movie starts from a savestate, not from power-on. Savestate-based movies are not supported."; return false; }
    if (m.cmd.empty()) { err = "no input lines (they start with \"|\") were found."; return false; }
    m.n = (int)m.cmd.size(); if (hd.count("palFlag")) m.pal = hd["palFlag"] == "1" ? 1 : 0; if (hd.count("romFilename")) m.rom = hd["romFilename"];
    if (hd.count("fourscore") && hd["fourscore"] == "1") m.note = "Four Score movie: only players 1 and 2 are used";
    return true;
}
bool movieParseBK2(const std::string& log, const std::string& hdr, Movie& m, std::string& err) {
    m = Movie(); m.fmt = "BK2";
    std::regex sv("^StartsFrom(Savestate|SaveRam)\\s+true", std::regex::icase | std::regex::multiline);
    if (std::regex_search(hdr, sv)) { err = "this movie starts from a savestate or save RAM, not from power-on."; return false; }
    std::smatch pm; std::regex plr("^Platform\\s+(\\S+)", std::regex::icase | std::regex::multiline);
    if (std::regex_search(hdr, pm, plr)) { std::string pl = pm[1]; for (auto& c : pl) c = (char)toupper((unsigned char)c); if (pl != "NES" && pl != "FDS" && pl != "FAMICOM") { err = "this movie is for " + pm[1].str() + ", not the NES."; return false; } }
    std::vector<std::string> names, rows; bool haveNames = false;
    for (auto& raw : splitLines(log)) {
        size_t a = raw.find_first_not_of(" \t"), b = raw.find_last_not_of(" \t"); std::string l = a == std::string::npos ? "" : raw.substr(a, b - a + 1);
        if (l.compare(0, 7, "LogKey:") == 0) { haveNames = true; std::string s = l.substr(7); for (auto& c : s) if (c == '#') c = '|'; for (auto& t_ : splitBar(s)) { size_t x = t_.find_first_not_of(" \t"), y = t_.find_last_not_of(" \t"); if (x != std::string::npos) names.push_back(t_.substr(x, y - x + 1)); } }
        else if (!l.empty() && l[0] == '|') { std::string r; for (char c : l) if (c != '|') r += c; rows.push_back(r); }
    }
    if (!haveNames || rows.empty()) { err = "the input log has no LogKey or no frames."; return false; }
    if (rows[0].size() != names.size()) { err = "the input log has a layout this emulator does not understand (extra analog controls?)."; return false; }
    struct B { int i, pl, mk; }; std::vector<B> btn; int ri = -1, pi = -1;
    static const std::pair<const char*, int> BB[] = {{"Up", 16}, {"Down", 32}, {"Left", 64}, {"Right", 128}, {"Start", 8}, {"Select", 4}, {"B", 2}, {"A", 1}};
    for (size_t i = 0; i < names.size(); i++) {
        const std::string& n = names[i];
        if (n.size() > 3 && n[0] == 'P' && (n[1] == '1' || n[1] == '2') && n[2] == ' ') { for (auto& q : BB) if (n.substr(3) == q.first) btn.push_back({(int)i, n[1] - '0', q.second}); }
        else if (n == "Reset") ri = (int)i; else if (n == "Power") pi = (int)i;
    }
    auto on = [](const std::string& r, int i) { return i < (int)r.size() && r[i] != '.' && r[i] != ' '; };
    for (auto& r : rows) { int x = 0, y = 0; for (auto& b : btn) if (on(r, b.i)) { if (b.pl == 1) x |= b.mk; else y |= b.mk; } m.cmd.push_back((u8)((ri >= 0 && on(r, ri) ? 1 : 0) | (pi >= 0 && on(r, pi) ? 2 : 0))); m.p1.push_back((u8)x); m.p2.push_back((u8)y); }
    m.n = (int)rows.size(); std::smatch gm; std::regex gr("^GameName\\s+(.*)$", std::regex::icase | std::regex::multiline); if (std::regex_search(hdr, gm, gr)) { m.rom = gm[1]; while (!m.rom.empty() && isspace((unsigned char)m.rom.back())) m.rom.pop_back(); }
    return true;
}
bool movieParseRaw(const uint8_t* u, size_t len, bool two, Movie& m, std::string& err) {
    m = Movie(); m.fmt = "R08"; size_t k = two ? 2 : 1, n = len / k; if (!n) { err = "the file is empty."; return false; }
    auto f = [](int vv) { int o = 0; for (int i = 0; i < 8; i++) if (vv >> (7 - i) & 1) o |= 1 << i; return o; };
    for (size_t i = 0; i < n; i++) { m.cmd.push_back(0); m.p1.push_back((u8)f(u[i * k])); m.p2.push_back((u8)(two ? f(u[i * k + 1]) : 0)); }
    m.n = (int)n; m.note = "bit order assumed: A is the top bit"; return true;
}
static void tasRam() { for (int i = 0; i < 2048; i++) ram[i] = tasRamMode == 2 ? 255 : tasRamMode == 1 ? ((i & 4) ? 255 : 0) : 0; }
bool movieStart(const Movie& m, std::string& err) {
    if (!running) { err = "Load a ROM first, then start the movie."; return false; }
    if (m.pal >= 0 && m.pal != reg) setRegionImpl(m.pal);
    delete tas; tas = nullptr; reset_(!hasBattery); tasRam(); latch2 = 0;
    tas = new Tas(); tas->m = m; tas->pos = 0; tas->cur = tas->cur2 = 0; tas->on = true; tas->hi = -1; tas->hAt = 0; tas->armed = 0; tas->ci = -1; tas->pcmd = 0;
    tas->live2 = !std::any_of(m.p2.begin(), m.p2.end(), [](u8 x) { return x != 0; }); paused = false;
    tasLast = std::string("Playing from power-on...") + (tas->live2 ? " Player 2 is free (the movie has no player 2 input)." : ""); return true;
}
void movieStop(bool quiet) { if (tas && tas->on && !quiet) tasLast = "Movie stopped. You have control."; delete tas; tas = nullptr; }
bool movieActive() { return tas && tas->on; }
std::string movieStatus() { return tasLast; }
static void tasEnter(int i, bool late) {
    Movie& m = tas->m;
    if (i < 0 || i >= m.n) { tas->cur = tas->cur2 = 0; return; }
    if (i != tas->ci) { tas->ci = i; int c = m.cmd[i]; if (c) { if (late) tas->pcmd = c; else if (c & 2) { reset_(!hasBattery); tasRam(); } else if (c & 1) softResetKeepMovie(); } }
    tas->cur = m.p1[i]; tas->cur2 = m.p2[i];
}
static void tasHalf() { int h = tas->hi; tas->hi = -1; if (h >= 0) tasEnter(h, true); }
static void tasTick() {
    if (!tas || !tas->on) return;
    if (tas->pcmd) { int c = tas->pcmd; tas->pcmd = 0; if (c & 2) { reset_(!hasBattery); tasRam(); } else if (c & 1) softResetKeepMovie(); }
    Movie& m = tas->m; double off = tasOffset, tt = tas->pos++ - off; int i = (int)std::floor(tt + 1e-9); double fr = tt - i;
    if (i >= m.n) { tas->cur = tas->cur2 = 0; tas->on = false; tasLast = "Movie finished after " + std::to_string(m.n) + " frames. You have control again."; msg(tasLast); return; }
    tasEnter(i, false); tas->hi = -1;
    if (fr > 1e-6) { double at = 241 * 341 + (1 - fr) * SL * 341; bool wrap = at >= SL * 341; tas->hi = i + 1; tas->hAt = wrap ? at - SL * 341 : at; tas->armed = wrap ? 0 : 1; }
    if (i < 0) { tas->cur = tas->cur2 = 0; return; }
    if (!ffw || !(i & 7)) {
        auto bt_ = [](int vv) { std::string s; for (char k : std::string("RLDUTSBA")) { int bit = k == 'R' ? 128 : k == 'L' ? 64 : k == 'D' ? 32 : k == 'U' ? 16 : k == 'T' ? 8 : k == 'S' ? 4 : k == 'B' ? 2 : 1; s += (vv & bit) ? k : '.'; } return s; };
        tasLast = "Frame " + std::to_string(i) + " / " + std::to_string(m.n) + "   P1 " + bt_(tas->cur) + "  P2 " + bt_(tas->live2 ? (tas->cur2 | keys2) : tas->cur2);
    }
}

// ---- debugging helpers ----------------------------------------------------------------------------------
int ppuPeek(int addr) { gNoLatch = true; int r = ppuRd(addr); gNoLatch = false; return r; }
void ppuPoke(int addr, int val) { addr &= 0x3fff; if (gm && addr < 0x2000) { int c = gs.c[addr >> 10]; if (c >= 0 && (size_t)c + (addr & 0x3ff) < chr.size()) chr[c + (addr & 0x3ff)] = (u8)val; } else if (addr < 0x2000 && !chrRam) { int i = mapper == 4 ? mmcChr(addr) : mapper == 1 ? m1chr(addr) : mapper == 90 ? jyC[addr >> 10] + (addr & 0x3ff) : mapper == 5 ? m5chr(addr) : (mapper == 3 ? chrB << 13 : 0) + addr; if ((size_t)i < chr.size()) chr[i] = (u8)val; } else ppuWr(addr, val); }
int cpuPeek(int a) {
    a &= 0xffff;
    if (a < 0x2000) return ram[a & 0x7ff];
    if (mapper == 186 && a >= 0x4400) return sbRd(a);
    if (gm && a >= 0x6000) return gPeek(a);
    if (a >= 0x8000) {
        if (mapper == 20) return fdsRd(a);
        if (mapper == 63) { int o = m63p[a >> 13 & 3]; return o < 0 ? 0 : PRG(o + (a & 0x1fff)); }
        if (mapper == 90) return PRG(jyP[a >> 13 & 3] + (a & 0x1fff));
        if (mapper == 5) { int o = m5p[a >> 13 & 3]; return o >= 0 ? PRG(o + (a & 0x1fff)) : ((size_t)(-o - 1 + (a & 0x1fff)) < sram.size() ? sram[-o - 1 + (a & 0x1fff)] : 0); }
        int n = (int)prg.size(); if (!n) return 0;
        return PRG(mapper == 4 ? mmcPrg(a) : mapper == 1 ? m1prg(a) : mapper == 2 ? (a < 0xC000 ? prgB * 16384 + (a & 0x3fff) : n - 16384 + (a & 0x3fff)) : (a & 0x7fff) % n);
    }
    if (a >= 0x6000) { if (mapper == 20) return fdsRam[a - 0x6000]; if (mapper == 5) return (size_t)(m5rb * 8192 + a - 0x6000) < sram.size() ? sram[m5rb * 8192 + a - 0x6000] : 0; return (size_t)(a - 0x6000) < sram.size() ? sram[a - 0x6000] : 0; }
    return 0;
}
void cpuPoke(int a, int vv) { a &= 0xffff; if (a < 0x2000) ram[a & 0x7ff] = (u8)vv; else if (mapper == 186 && a >= 0x4400 && a < 0x8000) sbWr(a, vv); else if (a >= 0x6000 && a < 0x8000 && (size_t)(a - 0x6000) < sram.size()) sram[a - 0x6000] = (u8)vv; }
// Where does a CPU address read from right now? Runs cpuPeek() once and looks at which PRG byte it touched, so every mapper (including the
// generic engine) is followed without a second copy of its banking logic. -1 = not PRG (RAM, registers, open bus, CHR, the Study Box).
int cpuPrgOffset(int a) {
    a &= 0xffff; if (a < 0x6000 || mapper == 186 || prg.empty()) return -1;
    gPrgProbe = -1; int v = cpuPeek(a); int i = gPrgProbe; gPrgProbe = -1;
    return i >= 0 && (size_t)i < prg.size() && prg[i] == v ? i : -1;
}
// Writes one byte of code or data for the assembler: RAM and work RAM are written like cpuPoke does, PRG ROM is patched in place (the same image the
// memory viewer edits and "Save ROM" writes out). Returns 0 = that address cannot be written, 1 = RAM, 2 = PRG ROM.
int cpuWriteCode(int a, int v) {
    a &= 0xffff; v &= 255;
    if (a < 0x2000) { ram[a & 0x7ff] = (u8)v; return 1; }
    if (a < 0x6000 || mapper == 186) return 0;
    if (mapper == 20) { if (a < 0xe000) { fdsRam[a - 0x6000] = (u8)v; return 1; } }      // FDS: the disk RAM at $6000-$DFFF (the BIOS above it is ROM)
    int o = cpuPrgOffset(a); if (o >= 0) { prg[o] = (u8)v; return 2; }
    if (a < 0x8000 && mapper != 5 && mapper != 20 && (size_t)(a - 0x6000) < sram.size()) {   // battery / work RAM; put back if the board maps it elsewhere
        u8 old = sram[a - 0x6000]; sram[a - 0x6000] = (u8)v;
        if (cpuPeek(a) == v) return 1;
        sram[a - 0x6000] = old;
    }
    return 0;
}
CpuRegs cpuRegs() { return {A, X, Y, sp, pc, p, cyc, ctrl, mask, v, t}; }
double rawPdot() { return pdot; }

// ---- save states ----------------------------------------------------------------------------------------
struct Ser {
    bool w_; std::vector<u8> b; size_t pos = 0; bool bad = false;
    template <class Tt> void v(Tt& x) { if (w_) { const u8* q = (const u8*)&x; b.insert(b.end(), q, q + sizeof(Tt)); } else { if (pos + sizeof(Tt) > b.size()) { bad = true; return; } memcpy(&x, &b[pos], sizeof(Tt)); pos += sizeof(Tt); } }
    void raw(void* q, size_t n) { if (w_) { b.insert(b.end(), (u8*)q, (u8*)q + n); } else { if (pos + n > b.size()) { bad = true; return; } memcpy(q, &b[pos], n); pos += n; } }
    void vec(std::vector<u8>& x) { u32 n = (u32)x.size(); v(n); if (!w_) { if (bad || n > (1u << 26) || pos + n > b.size()) { bad = true; return; } x.resize(n); } raw(x.data(), n); }
};
static void serialize(Ser& s) {
    s.v(A); s.v(X); s.v(Y); s.v(sp); s.v(pc); s.v(p); s.v(nmi); s.v(stall); s.v(bus); s.v(ibus); s.v(x5); s.v(cr); s.v(dmy); s.v(stepN); s.v(lastOp); s.v(icN); s.v(icI); s.v(iPoll); s.v(noInt);
    s.v(ctrl); s.v(mask); s.v(vbl); s.v(s0); s.v(ovf); s.v(v); s.v(t); s.v(fx); s.v(w); s.v(oa); s.v(buf); s.v(pb); s.v(debt); s.v(latch); s.v(latch2); s.v(strobe); s.raw(pa, 8);
    s.raw(ram, sizeof ram); s.vec(sram); s.raw(vram, sizeof vram); s.raw(pram, sizeof pram); s.raw(oam, sizeof oam); if (chrRam) s.vec(chr);
    s.v(ey); s.v(ex); s.v(bgLo); s.v(bgHi); s.v(atLo); s.v(atHi); s.v(latL); s.v(latH); s.v(ntL); s.v(atL); s.v(loL); s.v(hiL); s.v(dNA); s.v(atA); s.v(atS); s.v(paA); s.v(hiA); s.v(oddF);
    s.v(mk); s.v(mkP); s.v(mkAt); s.v(vP); s.v(vPAt); s.raw(sLo, 64); s.raw(sHi, 64); s.raw(sAt, 64); s.raw(sXc, 64); s.v(sCnt); s.v(s0f); s.v(mxM); s.v(mxAt); s.v(mxLo); s.v(mxHi);
    s.raw(sec, 32); s.raw(oamCr, 32); s.v(oamEn); s.v(oFz); s.v(seA); s.v(inRg); s.v(cpDone); s.v(cpBuf); s.v(s0Add); s.v(ovBug); s.v(sCount); s.v(s0Vis); s.v(sp0N); s.v(fcDone); s.v(rdA);
    s.v(secSkip); s.v(vPre); s.v(busV); s.v(bLo); s.v(bHi); s.v(rdAbs); s.v(rdAd); s.v(oaEv); s.v(lastD4014); s.v(tHi);
    s.v(vert); s.v(prgB); s.v(chrB); s.raw(R, sizeof R); s.v(bsel); s.v(mlat); s.v(mcnt); s.v(mrel); s.v(men); s.v(irq); s.v(cpro); s.v(m63l); s.raw(m63p, sizeof m63p); s.v(one);
    s.v(m1s); s.v(m1c); s.v(m1ctl); s.v(m1c0); s.v(m1c1); s.v(m1p);
    s.v(jy);
    s.v(m5pm); s.v(m5cm); s.v(m5rb); s.v(m5xm); s.raw(m5nt, sizeof m5nt); s.v(m5ft); s.v(m5fa); s.v(m5hi); s.v(m5last); s.v(m5p1); s.v(m5p2); s.v(m5cmp); s.v(m5ien); s.v(m5pend); s.v(m5in); s.v(m5cnt); s.v(m5ma); s.v(m5mb);
    s.v(m5se); s.v(m5ss); s.v(m5st); s.v(m5sy); s.v(m5s2); s.v(m5pcm); s.v(m5pcmRd); s.v(m5pcmIe); s.v(m5pcmIrq); s.v(m5fc); s.raw(m5r, 4); s.raw(m5c, sizeof m5c); s.raw(m5ex, sizeof m5ex); s.raw(m5a, sizeof m5a);
    s.v(fd); s.v(fsa); s.raw(fdsRam, sizeof fdsRam); s.v(fdsIns); s.v(fdsSide);
    s.v(P[0]); s.v(P[1]); s.v(T); s.v(N); s.v(D); s.v(fc); s.v(fm); s.v(odd_); s.v(ph); s.v(sm); s.v(sn); s.v(smF); s.v(fLp); s.v(fIrq); s.v(fInh); s.v(fDly); s.v(fNew); s.v(fAck); s.v(fClr);
    s.v(cyc); s.v(dmcReq); s.v(dmcDly); s.v(pRstUntil); s.v(reg);
    s.v(epSeen); if (!ep) ep = epNew(); s.raw(ep, sizeof(Ep));
    if (gm) {
        s.v(gs);
        if (!chrRam && gCramBase >= 0) { std::vector<u8> t; if (s.w_) t.assign(chr.begin() + gCramBase, chr.end()); s.vec(t); if (!s.w_ && !s.bad && gCramBase + t.size() == chr.size()) std::copy(t.begin(), t.end(), chr.begin() + gCramBase); }
    }
    if (vsOn) { s.v(vsDipV); s.v(vsPpuT); s.v(vsSwap); s.v(vsSvc); s.v(vsCoinT); s.raw(vsNt, sizeof vsNt); }
    if (mapper == 186) { s.v(sb); s.raw(sbRamA, sizeof sbRamA); s.raw(sbNtExt, sizeof sbNtExt); s.v(sbOut); }
    if (animOn) { s.v(animTime); s.v(animPcmPos); s.v(nsfAcc); s.v(animLastLoop); s.v(animEnded); s.v(animMute); s.v(nsfHalt); s.v(nsfCalls); }
}
std::vector<uint8_t> saveState() {
    Ser s; s.w_ = true; u32 magic = 0x31534E46u; s.v(magic); u32 ver = 1; s.v(ver);
    u32 idn = (u32)romId.size(); s.v(idn); s.raw((void*)romId.data(), idn); int mp = mapper; s.v(mp);
    serialize(s); return s.b;
}
bool loadState(const uint8_t* d, size_t n, std::string& err) {
    if (!running) { err = "Load a ROM before loading a state."; return false; }
    Ser s; s.w_ = false; s.b.assign(d, d + n); u32 magic = 0, ver = 0, idn = 0; int mp = 0; s.v(magic); s.v(ver); s.v(idn);
    if (s.bad || magic != 0x31534E46u || ver != 1 || idn > 64 || s.pos + idn > n) { err = "not a FlipNES save state"; return false; }
    std::string id((const char*)d + s.pos, idn); s.pos += idn; s.v(mp);
    if (id != romId || mp != mapper) { err = "This state belongs to a different game."; return false; }
    size_t expect = saveState().size(); if (expect != n) { err = "This state is damaged or was saved by another version."; return false; }
    panic_(); movieStop(true);
    serialize(s);
    { int np = N.per, dr = D.rate; setRegionImpl(reg); N.per = np; D.rate = dr; }
    if (gm) gLine = gLineCalc();
    if (vsOn) { if (!vsValidPpu(vsPpuT)) vsPpuT = vsPpuAuto; vsBuildPalette(); }
    if (mapper == 90) jyUpd(); if (mapper == 5) m5upd(); if (mapper == 63) m63map(m63l); if (mapper == 1) { m1ls = -1; }
    if (animOn) animBufIdx = -1;
    epUpd(); epAc = 0; epM = 0; epN = 0; eLast = 0; hit = -1; audioClear(); midiInit_();
    if (hooks.audio) hooks.audio(nullptr, -1);
    return true;
}

// ---- init -----------------------------------------------------------------------------------------------
void init() {
    for (int i = 0; i < 256; i++) { int r = 0; for (int b = 0; b < 8; b++) if (i >> b & 1) r |= 128 >> b; REV[i] = (u8)r; }
    memset(IMPL, 0, sizeof IMPL); for (int o : {0x0a, 0x2a, 0x4a, 0x6a, 0x88, 0xa8, 0xc8, 0xe8, 0x18, 0x38, 0x58, 0x78, 0x98, 0xb8, 0xd8, 0xf8, 0x8a, 0xaa, 0xca, 0xea, 0x9a, 0xba, 0x1a, 0x3a, 0x5a, 0x7a, 0xda, 0xfa}) IMPL[o] = 1;
    for (int i = 0; i < 32768; i++) { chtV[i] = -1; chtC[i] = -1; }
    uint32_t o[64]; for (int i = 0; i < 64; i++) o[i] = FLIPNES_ORIG_PAL[i]; setPaletteRGB(o); palPresetApply("hw", 56, 72);
    sram.assign(8192, 0); apuInit(); epReset(); setRegionImpl(0);
}
void setOutputRate(double hz) { outRate = hz; if (hz > 0) cps = cpuHz / hz; }

} // namespace nes
