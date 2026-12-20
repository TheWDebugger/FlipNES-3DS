// Included by nes_core.cpp after core_gmap3.inl. Nintendo Vs. UniSystem support: RGB PPU palettes (RP2C03/RC2C03/RC2C05, four RP2C04 variants),
// coin / service / DIP switch inputs, ROM detection (NES 2.0 header, or a file-name hint for plain iNES files).
// Sources: NESdev wiki "Vs. System", "PPU palettes" and "NES 2.0". The controller port wiring is in core_cpu.inl (vsRd / vsIn).
//
// Not supported: DualSystem games (two CPUs / two screens) and the extra protection chips of RBI Baseball, TKO Boxing, Super Xevious and
// Ice Climber (Japan); their register tables are not documented anywhere that was available when this was written.
namespace nes {

void repaintFromIndices();

// 64 colours each, three digits per colour (red, green, blue; 0-7), straight from the NESdev wiki tables.
static const char* const VS_PAL_2C03 =
    "333,014,006,326,403,503,510,420,320,120,031,040,022,000,000,000,"
    "555,036,027,407,507,704,700,630,430,140,040,053,044,000,000,000,"
    "777,357,447,637,707,737,740,750,660,360,070,276,077,000,000,000,"
    "777,567,657,757,747,755,764,772,773,572,473,276,467,000,000,000";
static const char* const VS_PAL_2C04[4] = {
    "755,637,700,447,044,120,222,704,777,333,750,503,403,660,320,777,"
    "357,653,310,360,467,657,764,027,760,276,000,200,666,444,707,014,"
    "003,567,757,070,077,022,053,507,000,420,747,510,407,006,740,000,"
    "000,140,555,031,572,326,770,630,020,036,040,111,773,737,430,473",
    "000,750,430,572,473,737,044,567,700,407,773,747,777,637,467,040,"
    "020,357,510,666,053,360,200,447,222,707,003,276,657,320,000,326,"
    "403,764,740,757,036,310,555,006,507,760,333,120,027,000,660,777,"
    "653,111,070,630,022,014,704,140,000,077,420,770,755,503,031,444",
    "507,737,473,555,040,777,567,120,014,000,764,320,704,666,653,467,"
    "447,044,503,027,140,430,630,053,333,326,000,006,700,510,747,755,"
    "637,020,003,770,111,750,740,777,360,403,357,707,036,444,000,310,"
    "077,200,572,757,420,070,660,222,031,000,657,773,407,276,760,022",
    "430,326,044,660,000,755,014,630,555,310,070,003,764,770,040,572,"
    "737,200,027,747,000,222,510,740,653,053,447,140,403,000,473,357,"
    "503,031,420,006,407,507,333,704,022,666,036,020,111,773,444,707,"
    "757,777,320,700,760,276,777,467,000,750,637,567,360,657,077,120"};

static bool vsValidPpu(int t) { return t == 0 || (t >= 2 && t <= 5) || (t >= 8 && t <= 11); }
static const char* vsPpuNameOf(int t) {
    switch (t) {
    case 0: return "RP2C03 / RC2C03"; case 2: return "RP2C04-0001"; case 3: return "RP2C04-0002"; case 4: return "RP2C04-0003"; case 5: return "RP2C04-0004";
    case 8: return "RC2C05-01"; case 9: return "RC2C05-02"; case 10: return "RC2C05-03"; case 11: return "RC2C05-04";
    }
    return "?";
}
static void vsBuildPalette() {
    const char* s = vsPpuT >= 2 && vsPpuT <= 5 ? VS_PAL_2C04[vsPpuT - 2] : VS_PAL_2C03;     // 2C03 and 2C05 share one palette
    for (int i = 0; i < 64; i++, s += 4) {
        int c[3]; for (int k = 0; k < 3; k++) c[k] = ((s[k] - '0') * 255 + 3) / 7;
        vsPalA[i] = 0xff000000u | (u32)c[2] << 16 | (u32)c[1] << 8 | (u32)c[0];
    }
}
static inline u32 vsPcol(int v) {                       // an RGB PPU sets an emphasised channel to full brightness instead of dimming the others
    u32 c = vsPalA[v & 63]; int e = v >> 6;
    if (e) { u32 r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255; if (e & 1) r = 255; if (e & 2) g = 255; if (e & 4) b = 255; c = 0xff000000u | b << 16 | g << 8 | r; }
    return c;
}

// ---- file-name hints for plain iNES files (they carry no PPU type) ----
static std::string vsHintName;
static bool vsHas(const std::string& s, const char* k) { return s.find(k) != std::string::npos; }
// returns the PPU type the game shipped with (-1 = no idea); hw receives the protection hardware type (0 = none)
static int vsGuess(std::string s, int& hw) {
    for (char& c : s) { c = (char)tolower((unsigned char)c); if (c == '_' || c == '-') c = ' '; }
    { std::string t; for (char c : s) if (!(c == ' ' && !t.empty() && t.back() == ' ')) t += c; s = t; }
    hw = 0; bool jp = vsHas(s, "japan") || vsHas(s, "(j") || vsHas(s, "(jp");
    if (vsHas(s, "jajamaru") || vsHas(s, "ninja jaja")) return 8;
    if (vsHas(s, "bomb jack")) return 9;
    if (vsHas(s, "gumshoe")) return 10;
    if (vsHas(s, "clu clu")) return 11;
    if (vsHas(s, "ice climber")) { if (jp) hw = 4; return 11; }
    if (vsHas(s, "super mario") || vsHas(s, "vs. smb") || vsHas(s, "vs smb")) return 11;
    if (vsHas(s, "excite")) return jp ? 11 : 4;
    if (vsHas(s, "duck hunt") || vsHas(s, "tennis") || vsHas(s, "mahjong") || vsHas(s, "mahjang") || vsHas(s, "star luster")) return 0;
    if (vsHas(s, "pinball")) return jp ? 0 : 2;
    if (vsHas(s, "stroke") || vsHas(s, "golf")) return (!jp || vsHas(s, "ladies")) ? 3 : 0;
    if (vsHas(s, "castlevania") || vsHas(s, "slalom") || vsHas(s, "wrecking") || vsHas(s, "bungeling")) return 3;
    if (vsHas(s, "mach rider")) return vsHas(s, "endurance") ? 3 : 2;
    if (vsHas(s, "soccer")) return jp ? 3 : 4;
    if (vsHas(s, "balloon") || vsHas(s, "dr. mario") || vsHas(s, "dr mario") || vsHas(s, "drmario") || vsHas(s, "goonies")) return 4;
    if (vsHas(s, "tko") || vsHas(s, "t.k.o")) { hw = 2; return 4; }
    if (vsHas(s, "xevious")) { hw = 3; return 2; }
    if (vsHas(s, "baseball")) { if (vsHas(s, "rbi") || vsHas(s, "r.b.i") || vsHas(s, "atari")) hw = 1; return 2; }
    if (vsHas(s, "freedom force") || vsHas(s, "gradius") || vsHas(s, "hogan") || vsHas(s, "platoon") || vsHas(s, "top gun") || vsHas(s, "battle city") ||
        vsHas(s, "sky kid") || vsHas(s, "skykid") || vsHas(s, "tetris")) return 2;
    return -1;
}

static bool vsInfoHdr = false, vsInfoKnown = false;
static std::string vsNote;
static bool vsRegAuto = false;                          // plain iNES file on an RC2C05: the register order is probed after loading
static std::string vsInfoText;
static void vsMakeInfo(bool fromHeader, bool known) {
    vsInfoHdr = fromHeader; vsInfoKnown = known;
    char b[320];
    snprintf(b, sizeof b, "Vs. System: PPU %s (%s), player 1 on %s, DIP %02X.", vsPpuNameOf(vsPpuT), fromHeader ? "from the header" : known ? "guessed from the file name" : "default; choose it in the Vs. System menu",
             vsSwap ? "$4017" : "$4016", vsDipV & 255);
    vsInfoText = b;
    if (vsHw >= 1 && vsHw <= 4) vsInfoText += " This game has a protection chip that is not emulated and may not work.";
}
// d = iNES header. Returns false (with err) for DualSystem games. Called by the loader once the ROM is accepted.
static bool vsSetup(const u8* d, bool n2, std::string& err) {
    vsOn = false;
    bool flag = (d[7] & 3) == 1;                         // iNES: bit 0 = Vs. System; NES 2.0: console type 1
    if (!flag && gOrig != 99 && gOrig != 151) return true;   // mapper 99 (and 151, the Vs. VRC1) only exist on Vs. boards; many dumps leave the flag clear
    int t = -1, hw = 0; bool hdr = false, known = false; vsSwap = false;
    if (n2 && flag) {
        t = d[13] & 15; hw = d[13] >> 4; hdr = true;
        int dev = d[15] & 0x3f; if (dev == 5) vsSwap = true;       // default expansion device: Vs. controllers, player 1 on $4017
        if (hw == 5 || hw == 6) { err = "This is a Vs. DualSystem game (it needs two consoles and two screens), which is not supported."; return false; }
    }
    if (!vsValidPpu(t)) { hdr = false; t = -1; }
    if (t < 0) { int h2 = 0; t = vsGuess(vsHintName, h2); if (t >= 0) { known = true; hw = h2; } }
    if (t < 0) t = 0;
    vsNote.clear(); vsOn = true; vsPpuAuto = vsPpuT = t; vsHw = hw; vsDipV = 0; vsRegSwap = t >= 8; vsRegAuto = !hdr && t >= 8; vsCoinT[0] = vsCoinT[1] = 0; vsSvc = false;
    memset(vsNt, 0, sizeof vsNt); vsBuildPalette(); vsMakeInfo(hdr, known);
    return true;
}
static void reset_(bool clearSram);
// Plain iNES dumps of RC2C05 games come in two flavours: the original code (PPUCTRL written to $2001) and dumps patched for a normal PPU. There is no way to tell
// from the header, so the game is booted with each register order in turn and the first one that gets the background switched on within 50 frames wins.
static void vsProbe() {
    if (!vsOn || !vsRegAuto) return;
    bool first = vsRegSwap; int ok = -1;
    for (int a = 0; a < 2 && ok < 0; a++) {
        vsRegSwap = a == 0 ? first : !first; reset_(true);
        for (int f = 0; f < 50 && ok < 0; f++) { runFrame(); if (mask & 8) ok = a; }
    }
    vsRegSwap = (ok == 1) ? !first : first; vsRegAuto = false;
    // Original code (swapped registers) belongs to the RC2C05 palette. A dump that works with the normal order was patched for the older belief that these games ran on
    // an RP2C04-0004, and its colour data only looks right with that palette (checked with a Vs. Super Mario Bros. dump).
    vsNote.clear();
    if (ok >= 0 && !vsRegSwap && vsPpuT >= 8) { vsPpuAuto = vsPpuT = 5; vsBuildPalette(); vsNote = " Normal register order, so this dump uses the RP2C04-0004 palette."; }
    vsMakeInfo(vsInfoHdr, vsInfoKnown); reset_(true);
}
static void vsReset() { vsCoinT[0] = vsCoinT[1] = 0; memset(vsNt, 0, sizeof vsNt); if (vsOn && mapper == 99) { gs.r[0] = 0; gUpd(); } }
static void vsTick() { for (int i = 0; i < 2; i++) if (vsCoinT[i] > 0) vsCoinT[i]--; }
static void vsW4016(int d) { if (vsOn && mapper == 99) { int b = d >> 2 & 1; if (gs.r[0] != b) { gs.r[0] = b; gUpd(); } } }   // the CHR (and Gumshoe PRG) bank bit

// ---- public API (declared in nes.h) ----
bool vsActive() { return vsOn; }
void vsNameHint(const std::string& n) { vsHintName = n; }
int vsPpuType() { return vsPpuT; }
int vsDetectedPpuType() { return vsPpuAuto; }
void vsSetPpuType(int t) { if (!vsOn) return; if (t < 0) t = vsPpuAuto; if (!vsValidPpu(t)) return; vsPpuT = t; vsBuildPalette(); repaintFromIndices(); }
const char* vsPpuName(int t) { return vsPpuNameOf(t); }
int vsDip() { return vsDipV & 255; }
void vsSetDip(int v) { vsDipV = v & 255; }
bool vsRegisterSwap() { return vsRegSwap; }
void vsSetRegisterSwap(bool b) { vsRegSwap = b; }
bool vsSwapPads() { return vsSwap; }
void vsSetSwapPads(bool b) { vsSwap = b; }
bool vsSwapStartSelect() { return vsSwapSS; }
void vsSetSwapStartSelect(bool b) { vsSwapSS = b; }
void vsInsertCoin(int slot) { if (vsOn && slot >= 0 && slot < 2) vsCoinT[slot] = 3; }       // ~50 ms: games want the line high for at least two frames
void vsSetService(bool on) { vsSvc = on; }
int vsHardware() { return vsOn ? vsHw : 0; }
std::string vsInfo() { if (!vsOn) return std::string(); return vsInfoText + (vsRegSwap ? " $2000/$2001 swapped." : "") + vsNote; }

} // namespace nes
