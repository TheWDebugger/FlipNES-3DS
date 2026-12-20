// FlipNES for Windows: native front end for the C++ port of the FlipNES emulation core.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include "app.h"
#include "audio.h"
#include "input.h"
#include "rewind.h"
#include "video.h"
#include <commctrl.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#define APP_VERSION L"2.1 (port of FlipNES 1.95)"

HWND hMain = nullptr; HINSTANCE hInst = nullptr; Ini cfg; std::wstring dataDir;

// ---- command ids -----------------------------------------------------------------------------------------------
enum {
    IDM_OPEN = 100, IDM_EXIT, IDM_FDSBIOS, IDM_FDSPATCH, IDM_FDSSAVE, IDM_FDSEJECT, IDM_FDSFLIP, IDM_STATE_SAVEFILE, IDM_STATE_LOADFILE, IDM_QSAVE, IDM_QLOAD, IDM_SHOT, IDM_GIF,
    IDM_PAUSE, IDM_SOFT, IDM_HARD, IDM_REGION_NTSC, IDM_REGION_PAL, IDM_BY_SPR, IDM_BY_L8, IDM_SWEEP, IDM_BGPAUSE,
    IDM_FULLSCREEN, IDM_INTSCALE, IDM_BILINEAR, IDM_SHOWFPS, IDM_PALLOAD, IDM_PALSAVE, IDM_VIDSETTINGS,
    IDM_CHEATS, IDM_HEX, IDM_ASM, IDM_PPU, IDM_CONTROLS, IDM_MOVIE_PLAY, IDM_MOVIE_STOP, IDM_MOVIE_OFFSET, IDM_ABOUT, IDM_KEYS, IDM_OPENFOLDER, IDM_OPPOSITES, IDM_TILES, IDM_SBBIOS, IDM_SBREWIND, IDM_SBNEXT, IDM_SBPREV, IDM_W2SB, IDM_W2SBFLAC, IDM_W2SBSPLIT, IDM_TPREP, IDM_TPLEVEL, IDM_TPEACH, IDM_TPOWN, IDM_TPGAP, IDM_TPPAGES, IDM_ANIMCONV, IDM_ANIMRESTART, IDM_ANIMINFO, IDM_ANIMPAL,
    IDM_RECENT = 200, IDM_SAVESLOT = 220, IDM_LOADSLOT = 240, IDM_SELSLOT = 260, IDM_SCALE = 280, IDM_ASPECT = 290, IDM_OVERSCAN = 295, IDM_FILTER = 300, IDM_PAL = 330,
    IDM_SPEED = 400, IDM_VOL = 410, IDM_LAT = 420, IDM_OUTPUT = 430, IDM_MIDI = 440, IDM_EPSM = 460, IDM_EPSMVOL = 465, IDM_TASRAM = 470, IDM_FDSSIDE = 480, IDM_GIFSKIP = 500, IDM_REWIND = 510, IDM_SBVOL = 520, IDM_ANIMVOL = 560, IDM_W2SBCH = 540, IDM_TPMODE = 545, IDM_TPCH = 550, IDM_VSCOIN = 700, IDM_VSDIP = 710, IDM_VSPPU = 720, IDM_VSPADS = 740, IDM_VSSS = 741, IDM_VSREG = 742,
};
static const int SCALES = 6, NSLOTS = 10;
static const int REWINDS[] = {0, 10, 30, 60, 120}; static const int REWIND_STEP = 2; static int rewSel = 2; static bool rewinding = false;   // rewind: history length in seconds, frames undone per displayed frame
static const int SBVOLS[] = {25, 50, 75, 100}; static bool animPalApplied = false; static HMENU hAnimMenu = nullptr, hVsMenu = nullptr; static const int SPEEDS[] = {25, 50, 100, 200, 400, 800}; static const int VOLS[] = {0, 50, 100, 150, 200}; static const int LATS[] = {30, 50, 100, 160};
enum { TID_FDS = 1, TID_SAVE = 2 };

// ---- state ------------------------------------------------------------------------------------------------------
static HWND hStatus = nullptr; static HMENU hMenu = nullptr, hFdsMenu = nullptr, hSbMenu = nullptr, hRecentMenu = nullptr, hSaveMenu = nullptr, hLoadMenu = nullptr, hMidiMenu = nullptr; static HACCEL hAccel = nullptr;
static std::wstring romPath, cfgPath; static bool fullscreen = false, modalLoop = false, inBackground = false, fpsShow = true;
static WINDOWPLACEMENT savedPlace = {sizeof(WINDOWPLACEMENT)}; static LONG savedStyle = 0;
static VideoFrame vf; static std::vector<uint32_t> scaledBuf; static int filterIdx = 0, scaleSel = 3, aspectSel = 0, overscanSel = 0, slotSel = 1, speedSel = 2, volSel = 2, latSel = 2, outSel = 0, midiDev = -1;
static std::vector<std::string> palIds; static std::string palId = "hw"; static int statusH = 22;
static std::vector<std::wstring> recent; static int fdsPendingSide = -1; static HMIDIOUT hmo = nullptr;
static GifWriter gif; static int gifSkip = 2, gifCount = 0; static std::wstring gifName; static double fpsVal = 0; static int fpsFrames = 0; static LARGE_INTEGER qpcFreq, fpsT0; static bool batteryDirty = false;
static std::wstring statusMsg; static DWORD statusUntil = 0;

std::wstring currentRomPath() { return romPath; }
static bool romActive() { return nes::running; }

// ---- helpers ---------------------------------------------------------------------------------------------------
static std::wstring appDir() { wchar_t b[MAX_PATH]; GetModuleFileNameW(nullptr, b, MAX_PATH); return dirName(b); }
static void initDataDir() {
    std::wstring exe = appDir();
    if (fileExists(exe + L"\\portable.txt")) dataDir = exe; else { wchar_t b[MAX_PATH]; DWORD n = GetEnvironmentVariableW(L"APPDATA", b, MAX_PATH); dataDir = (n && n < MAX_PATH) ? std::wstring(b) + L"\\FlipNES" : exe; }
    makeDirs(dataDir); for (const wchar_t* d : {L"states", L"saves", L"cheats", L"captures", L"screenshots"}) makeDirs(dataDir + L"\\" + d);
    cfgPath = dataDir + L"\\config.ini";
}
static void updateStatusParts() {
    if (!hStatus) return; RECT rc; GetClientRect(hMain, &rc); int w = rc.right; int parts[4] = {std::max(100, w - 360), std::max(160, w - 250), std::max(220, w - 120), -1}; SendMessageW(hStatus, SB_SETPARTS, 4, (LPARAM)parts);
}
void setStatus(const std::wstring& s) { statusMsg = s; statusUntil = GetTickCount() + 4000; if (hStatus) SendMessageW(hStatus, SB_SETTEXTW, 0, (LPARAM)s.c_str()); }
static bool liveKbOK = false;   // keyboard input allowed right now (set by the frame loop)
// Called by the core whenever the game latches the controllers, so the game sees the newest button state instead of the one from the start of the frame
static void liveInput() {
    static LARGE_INTEGER lastPoll; LARGE_INTEGER t; QueryPerformanceCounter(&t);
    if (rewinding || (lastPoll.QuadPart && (t.QuadPart - lastPoll.QuadPart) * 4000 < qpcFreq.QuadPart)) return;   // at most one real poll per 0.25 ms
    lastPoll = t; nes::keys = input::poll(0, liveKbOK); nes::keys2 = input::poll(1, liveKbOK);
    if (nes::vsActive()) nes::vsSetService(liveKbOK && (GetAsyncKeyState('9') & 0x8000) != 0);   // Vs. System service button: hold 9
}
static void setPart(int i, const std::wstring& s) { if (hStatus) SendMessageW(hStatus, SB_SETTEXTW, i, (LPARAM)s.c_str()); }
static void msgBox(const std::wstring& t, UINT icon = MB_ICONINFORMATION) { MessageBoxW(hMain, t.c_str(), L"FlipNES", MB_OK | icon); }
static void updateTitle() {
    std::wstring t = L"FlipNES"; if (romActive()) t += L" - " + baseName(romPath, true); if (nes::paused && romActive()) t += L"  [paused]"; SetWindowTextW(hMain, t.c_str());
}
static void cropValues(int& l, int& t, int& r, int& b) { l = t = r = b = 0; if (overscanSel >= 1) t = b = 8; if (overscanSel >= 2) l = r = 8; }

// ---- video ---------------------------------------------------------------------------------------------------------
static void renderFrame() {
    int l, t, r, b; cropValues(l, t, r, b);
    VideoExtra ex; ex.pxi = nes::vsActive() ? nullptr : nes::pxi;   /* Vs. System games run on an RGB PPU: their indices are not composite colours, so the NTSC stage then works from the RGB picture */ ex.backdropIdx = nes::pram[0] & 63; ex.backdrop = nes::backdropColor(); ex.parity = nes::frameParity();   // the capture-card filters work from the raw palette indices
    videoRender(nes::fb, filterIdx, l, t, r, b, vf, &ex);
}
static RECT videoArea() { RECT rc; GetClientRect(hMain, &rc); if (!fullscreen) rc.bottom = std::max(0L, rc.bottom - statusH); return rc; }
static double pixelAspect() { return aspectSel == 1 ? 8.0 / 7 : aspectSel == 2 ? (4.0 / 3) / (256.0 / 240) : 1.0; }
// Size of the displayed picture in "pixel" units. The capture-card filters bake their own 4:3 picture and black side bars into an 852x480 frame, so they ignore the crop and aspect settings.
static void dispSize(int cwPx, int chPx, double& w0, double& h0) { if (videoIsCapture(filterIdx)) { w0 = 240.0 * 852 / 480; h0 = 240; } else { w0 = cwPx * pixelAspect(); h0 = chPx; } }
static RECT destRect(const RECT& va, int cwPx, int chPx) {
    int vw = va.right - va.left, vh = va.bottom - va.top; double w0, h0; dispSize(cwPx, chPx, w0, h0); double s = std::min(vw / w0, vh / h0);
    if (cfg.geti("int_scale", 0) && s >= 1) s = std::floor(s);
    int dw = std::max(1, (int)std::lround(w0 * s)), dh = std::max(1, (int)std::lround(h0 * s)); RECT d; d.left = va.left + (vw - dw) / 2; d.top = va.top + (vh - dh) / 2; d.right = d.left + dw; d.bottom = d.top + dh; return d;
}
static void drawFrame(HDC dc) {
    RECT va = videoArea(); HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    if (!romActive() || vf.w == 0) {
        FillRect(dc, &va, black); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(170, 170, 170)); const wchar_t* t = L"Drop a .nes / .fds / .studybox / .nesanim / .zip file (or a .wav tape recording, .gif or .nsf to convert) here, or use File > Open (Ctrl+O)"; DrawTextW(dc, t, -1, &va, DT_CENTER | DT_VCENTER | DT_SINGLELINE); return;
    }
    int l, t, r, b; cropValues(l, t, r, b); RECT d = destRect(va, 256 - l - r, 240 - t - b);
    RECT s1 = {va.left, va.top, va.right, d.top}, s2 = {va.left, d.bottom, va.right, va.bottom}, s3 = {va.left, d.top, d.left, d.bottom}, s4 = {d.right, d.top, va.right, d.bottom};
    FillRect(dc, &s1, black); FillRect(dc, &s2, black); FillRect(dc, &s3, black); FillRect(dc, &s4, black);
    int dw = d.right - d.left, dh = d.bottom - d.top; BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    if (vf.soft || cfg.geti("bilinear", 0)) {
        scaledBuf.resize((size_t)dw * dh); scaleBilinear(vf.bgra.data(), vf.w, vf.h, scaledBuf.data(), dw, dh, vf.soft);
        bi.bmiHeader.biWidth = dw; bi.bmiHeader.biHeight = -dh; SetDIBitsToDevice(dc, d.left, d.top, dw, dh, 0, 0, 0, dh, scaledBuf.data(), &bi, DIB_RGB_COLORS);
    } else {
        bi.bmiHeader.biWidth = vf.w; bi.bmiHeader.biHeight = -vf.h; SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, d.left, d.top, dw, dh, 0, 0, vf.w, vf.h, vf.bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    }
}
static void present() { HDC dc = GetDC(hMain); if (dc) { drawFrame(dc); ReleaseDC(hMain, dc); } }
void repaintNow() { if (romActive()) renderFrame(); InvalidateRect(hMain, nullptr, FALSE); }
std::string currentPaletteId() { return palId; }
void applyPalette() { nes::palPresetApply(palId == "custom" ? "hw" : palId.c_str(), cfg.geti("pal_tint", 56), cfg.geti("pal_hue", 72)); nes::repaintFromIndices(); repaintNow(); }
static void resizeToScale(int s) {
    if (fullscreen) return; if (IsZoomed(hMain)) ShowWindow(hMain, SW_RESTORE);
    int l, t, r, b; cropValues(l, t, r, b); double w0, h0; dispSize(256 - l - r, 240 - t - b, w0, h0); int vw = (int)std::lround(w0 * s), vh = (int)std::lround(h0 * s);
    RECT rc = {0, 0, vw, vh + statusH}; DWORD st = GetWindowLongW(hMain, GWL_STYLE), ex = GetWindowLongW(hMain, GWL_EXSTYLE); AdjustWindowRectEx(&rc, st, TRUE, ex);
    SetWindowPos(hMain, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
static void toggleFullscreen() {
    if (!fullscreen) {
        GetWindowPlacement(hMain, &savedPlace); savedStyle = GetWindowLongW(hMain, GWL_STYLE); MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(MonitorFromWindow(hMain, MONITOR_DEFAULTTONEAREST), &mi);
        fullscreen = true; SetMenu(hMain, nullptr); ShowWindow(hStatus, SW_HIDE); SetWindowLongW(hMain, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(hMain, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        fullscreen = false; SetWindowLongW(hMain, GWL_STYLE, savedStyle); SetMenu(hMain, hMenu); ShowWindow(hStatus, SW_SHOW); SetWindowPlacement(hMain, &savedPlace); SetWindowPos(hMain, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    InvalidateRect(hMain, nullptr, TRUE);
}

// ---- files: battery saves, states, recent list ---------------------------------------------------------------------
static std::wstring safeName() { std::wstring b = baseName(romPath, false); for (auto& c : b) if (wcschr(L"\\/:*?\"<>|", c)) c = L'_'; return b; }
static std::wstring savPath() { return dataDir + L"\\saves\\" + safeName() + L"-" + W(nes::romId) + L".sav"; }
static std::wstring statePath(int slot) { return dataDir + L"\\states\\" + safeName() + L"-" + W(nes::romId) + L"_" + std::to_wstring(slot) + L".fns"; }
static void saveBattery() { if (!romActive() || !nes::hasBattery || nes::sram.empty()) return; writeFile(savPath(), nes::sram.data(), nes::sram.size()); batteryDirty = false; }
static void loadBattery() { if (!nes::hasBattery) return; std::vector<uint8_t> d; if (readFile(savPath(), d) && d.size() == nes::sram.size()) std::copy(d.begin(), d.end(), nes::sram.begin()); }
static void addRecent(const std::wstring& p) { recent.erase(std::remove(recent.begin(), recent.end(), p), recent.end()); recent.insert(recent.begin(), p); if (recent.size() > 10) recent.resize(10); }
static void quickState(bool save, int slot) {
    if (!romActive()) { setStatus(save ? L"Load a game before saving a state." : L"Load a game before loading a state."); return; }
    std::wstring p = statePath(slot);
    if (save) { auto d = nes::saveState(); if (writeFile(p, d.data(), d.size())) setStatus(L"State saved to slot " + std::to_wstring(slot) + L"."); else setStatus(L"Could not write the state file."); }
    else { std::vector<uint8_t> d; if (!readFile(p, d)) { setStatus(L"Slot " + std::to_wstring(slot) + L" is empty."); return; } std::string e; if (nes::loadState(d.data(), d.size(), e)) { setStatus(L"State loaded from slot " + std::to_wstring(slot) + L"."); if (nes::paused) { nes::runFrame(); renderFrame(); InvalidateRect(hMain, nullptr, FALSE); audio::clear(); } } else setStatus(L"Slot " + std::to_wstring(slot) + L": " + W(e)); }
}
static bool pickFile(bool save, const wchar_t* filter, const wchar_t* defExt, std::wstring& out, const std::wstring& initialName = L"") {
    wchar_t path[MAX_PATH] = L""; wcsncpy(path, initialName.c_str(), MAX_PATH - 1); OPENFILENAMEW of = {sizeof of}; of.hwndOwner = hMain; of.lpstrFilter = filter; of.lpstrFile = path; of.nMaxFile = MAX_PATH; of.lpstrDefExt = defExt; of.Flags = save ? OFN_OVERWRITEPROMPT : (OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST);
    if (!(save ? GetSaveFileNameW(&of) : GetOpenFileNameW(&of))) return false; out = path; return true;
}

// ---- options -> core -----------------------------------------------------------------------------------------------
static void midiClose() { if (hmo) { for (int c = 0; c < 16; c++) midiOutShortMsg(hmo, 0xB0 | c | (123 << 8)); midiOutClose(hmo); hmo = nullptr; } }
static void midiOpen() { midiClose(); if ((outSel == 1 && midiDev >= -1) || outSel == 4) { if (midiOutOpen(&hmo, (outSel == 4 || midiDev < 0) ? MIDI_MAPPER : (UINT)midiDev, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) hmo = nullptr; } }
static void applyOptions() {
    nes::outMode = outSel == 1 ? 1 : outSel == 3 ? 2 : outSel == 4 ? 3 : 0; nes::crushOn = outSel == 2;
    nes::epMode = cfg.geti("epsm", 0); nes::epVol = cfg.geti("epsm_vol", 1); nes::swOn = cfg.geti("sweep", 1) != 0; nes::bySpr = cfg.geti("by_spr", 0); nes::byL8 = cfg.geti("by_l8", 0);
    audio::setVolume(VOLS[volSel] / 100.0); nes::tasRamMode = cfg.geti("tas_ram", 0); nes::tasOffset = cfg.getd("tas_offset", -2.5);
}
static void midiSend(int a, int b, int c) { if (hmo) midiOutShortMsg(hmo, (DWORD)(a | b << 8 | c << 16)); }
static void startAudio() { int lat = LATS[latSel]; if (!audio::start(48000, lat)) setStatus(L"Could not open the sound device; running without sound."); nes::setOutputRate(48000); }

// ---- loading games and movies -------------------------------------------------------------------------------------
static bool loadMovieData(const std::wstring& path);
static bool openGame(const std::wstring& path);
static void loadVsSettings();
static void applyAnimPalette() {     // the palette stored in a .nesanim (when enabled) replaces the selected one while the animation is shown
    uint32_t rgb[64];
    if (nes::animIsActive() && cfg.geti("anim_filepal", 1) && nes::animGetPalette(rgb)) { nes::setPaletteRGB(rgb); animPalApplied = true; nes::repaintFromIndices(); repaintNow(); }
    else if (animPalApplied) { animPalApplied = false; applyPalette(); }
}
static void convertAnimationFiles(const tools::AnimPrefill& pf) { std::wstring out; if (tools::convertAnimation(hMain, pf, out)) openGame(out); }
static void convertWavRecording(const std::wstring& wav) { std::wstring out; if (tools::convertWavFile(hMain, wav, out)) openGame(out); }
static void prepareWavRecording(const std::wstring& wav) { std::wstring out; if (tools::prepareWavFile(hMain, wav, out)) convertWavRecording(out); }
static std::wstring pendingFds;
static bool loadFdsBios(const std::wstring& path, bool quiet) {
    std::vector<uint8_t> d; if (!readFile(path, d)) return false; if (d.size() == 8192 + 16) d.erase(d.begin(), d.begin() + 16);
    if (!nes::isFdsBios(d.data(), d.size())) { if (!quiet) msgBox(L"That does not look like an FDS BIOS (disksys.rom is 8192 bytes).", MB_ICONWARNING); return false; }
    std::string info; nes::fdsSetBios(d.data(), d.size(), cfg.geti("fds_patch", 1) != 0, info); cfg.sets("fds_bios", U8(path)); if (!quiet) setStatus(W(info)); return true;
}
static std::wstring pendingStudy;
static bool loadStudyBios(const std::wstring& path, bool quiet) {
    std::vector<uint8_t> d; if (!readFile(path, d)) return false;
    if (!nes::isStudyBoxBios(d.data(), d.size())) { if (!quiet) msgBox(L"That does not look like a Study Box BIOS (it should be a 262144 byte StudyBox.bin, with or without an iNES header).", MB_ICONWARNING); return false; }
    std::string info; nes::sbSetBios(d.data(), d.size(), info); cfg.sets("sb_bios", U8(path)); if (!quiet) setStatus(W(info)); return true;
}
static bool openGame(const std::wstring& path) {
    std::vector<uint8_t> d; if (!readFile(path, d)) { msgBox(L"Could not read " + path, MB_ICONERROR); return false; }
    std::wstring ext = extOf(path);
    if (ext == L".wav") { convertWavRecording(path); return false; }
    if (ext == L".gif" || ext == L".nsf") { tools::AnimPrefill pf; (ext == L".gif" ? pf.gif : pf.nsf) = path; convertAnimationFiles(pf); return false; }      // pictures and tunes are converted to .nesanim first     // a tape recording: convert it (and open the result if wanted)
    if (ext == L".zip") {
        std::vector<ZipEntry> es; std::vector<uint8_t> inner; bool got = false;
        if (zipList(d, es)) for (auto& e : es) { std::string n = lower(e.name); if (n.size() > 4 && (n.substr(n.size() - 4) == ".nes" || n.substr(n.size() - 4) == ".fds" || n.substr(n.size() - 4) == ".unf" || (n.size() > 8 && n.substr(n.size() - 8) == ".nesanim") || (n.size() > 9 && n.substr(n.size() - 9) == ".studybox"))) { got = zipRead(d, e, inner); break; } }
        if (!got) { msgBox(L"No .nes, .fds or .studybox file could be read from that .zip.", MB_ICONWARNING); return false; } d.swap(inner);
    }
    if (nes::isFdsBios(d.data(), d.size())) { std::string info; nes::fdsSetBios(d.data(), d.size(), cfg.geti("fds_patch", 1) != 0, info); cfg.sets("fds_bios", U8(path)); setStatus(W(info)); return true; }
    if (nes::isFdsDisk(d.data(), d.size()) && !nes::fdsHasBios()) { pendingFds = path; msgBox(L"This is a Famicom Disk System disk. Choose File > Load FDS BIOS first (a disksys.rom file); the disk starts as soon as the BIOS is loaded."); return false; }
    if (nes::isStudyBoxBios(d.data(), d.size())) { std::string info; nes::sbSetBios(d.data(), d.size(), info); cfg.sets("sb_bios", U8(path)); setStatus(W(info)); if (!pendingStudy.empty()) { std::wstring q = pendingStudy; pendingStudy.clear(); return openGame(q); } return true; }
    if (nes::isStudyBoxTape(d.data(), d.size()) && !nes::sbHasBios()) { pendingStudy = path; msgBox(L"This is a Fukutake Study Box tape. Choose File > Load Study Box BIOS first (a 256 KB StudyBox.bin); the tape starts as soon as the BIOS is loaded."); return false; }
    saveBattery(); std::string err; nes::setRegion(cfg.geti("region", 0)); nes::sbSetVolume(cfg.geti("sb_vol", 50) / 100.0); nes::animSetVolume(cfg.geti("anim_vol", 50) / 100.0);
    nes::vsNameHint(U8(baseName(path, true)));
    if (!nes::loadRom(d.data(), d.size(), err)) { msgBox(W(err), nes::fdsHasBios() ? MB_ICONWARNING : MB_ICONINFORMATION); return false; }
    rewinder::clear(); romPath = path; loadBattery(); addRecent(path); tools::romChanged(); audio::clear(); renderFrame(); updateTitle(); InvalidateRect(hMain, nullptr, FALSE);
    applyAnimPalette();
    setStatus(L"Loaded " + baseName(path, true) + (nes::animIsActive() ? std::wstring(L" (NES animation).") : L" (mapper " + std::to_wstring(nes::mapper) + L").")); applyOptions();
    if (nes::animIsActive()) { auto st = nes::animStatus(); if (!st.warning.empty()) setStatus(W(st.warning)); }
    if (nes::vsActive()) { loadVsSettings(); setStatus(L"Loaded " + baseName(path, true) + L". " + W(nes::vsInfo()) + L" Coins: 5 / 6, service: 9."); }
    return true;
}
static bool loadMovieData(const std::wstring& path) {
    if (!romActive()) { msgBox(L"Load a game first, then open the movie.", MB_ICONINFORMATION); return false; }
    std::vector<uint8_t> d; if (!readFile(path, d)) { msgBox(L"Could not read the movie file."); return false; }
    nes::Movie m; std::string err; std::wstring ext = extOf(path); bool ok = false;
    if (ext == L".bk2") {
        std::vector<ZipEntry> es; std::string log, hdr; if (zipList(d, es)) for (auto& e : es) { std::vector<uint8_t> x; std::string n = lower(e.name); if (n == "input log.txt" && zipRead(d, e, x)) log.assign((char*)x.data(), x.size()); else if (n == "header.txt" && zipRead(d, e, x)) hdr.assign((char*)x.data(), x.size()); }
        if (log.empty()) { msgBox(L"This does not look like a BizHawk .bk2 movie (no Input Log.txt)."); return false; } ok = nes::movieParseBK2(log, hdr, m, err);
    } else if (ext == L".r08") ok = nes::movieParseRaw(d.data(), d.size(), true, m, err);
    else { std::string t((char*)d.data(), d.size()); ok = nes::movieParseText(t, ext == L".fm3" ? "FM3" : "FM2", m, err); }
    if (!ok) { msgBox(L"This movie cannot be played: " + W(err), MB_ICONWARNING); return false; }
    nes::tasOffset = cfg.getd("tas_offset", -2.5); if (!nes::movieStart(m, err)) { msgBox(W(err)); return false; }
    audio::clear(); std::wstring note = m.note.empty() ? L"" : L" (" + W(m.note) + L")"; setStatus(L"Playing " + baseName(path, true) + L": " + std::to_wstring(m.n) + L" frames" + note + L"."); return true;
}

// ---- screenshots and GIF -----------------------------------------------------------------------------------------------
static std::wstring stamp() { SYSTEMTIME s; GetLocalTime(&s); wchar_t b[64]; _snwprintf(b, 64, L"%04d%02d%02d-%02d%02d%02d", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond); return b; }
static void croppedPicture(std::vector<uint32_t>& out, int& w, int& h) {
    if (videoIsCapture(filterIdx)) {                                  // screenshots and GIFs show the capture-card picture, bars included
        renderFrame(); w = vf.w; h = vf.h; out.resize(vf.bgra.size());
        for (size_t i = 0; i < out.size(); i++) { uint32_t p = vf.bgra[i]; out[i] = (p & 0xFF00FF00u) | (p >> 16 & 255) | (p & 255) << 16; }
        return;
    }
    std::vector<uint32_t> s; videoStage1(nes::fb, filterIdx, s); int l, t, r, b; cropValues(l, t, r, b); w = 256 - l - r; h = 240 - t - b; out.resize((size_t)w * h);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) out[(size_t)y * w + x] = s[(y + t) * 256 + x + l];
}
static void screenshot() {
    if (!romActive()) return; std::vector<uint32_t> px; int w, h; croppedPicture(px, w, h); auto png = pngEncode(px.data(), w, h);
    std::wstring p = dataDir + L"\\screenshots\\" + safeName() + L"_" + stamp() + L".png"; setStatus(writeFile(p, png.data(), png.size()) ? L"Screenshot saved: " + p : L"Could not save the screenshot.");
}
static int gifW = 0, gifH = 0;
static void gifToggle() {
    if (!gif.open) { if (!romActive()) return; std::vector<uint32_t> px; int w, h; croppedPicture(px, w, h); gif.begin(w, h); gifW = w; gifH = h; gifCount = 0; gifName = dataDir + L"\\captures\\" + safeName() + L"_" + stamp() + L".gif"; setStatus(L"Recording GIF... press F9 again to stop."); }
    else { auto d = gif.finish(); bool ok = writeFile(gifName, d.data(), d.size()); setStatus(ok ? L"GIF saved: " + gifName + L" (" + std::to_wstring(gif.frames) + L" frames)" : L"Could not save the GIF."); }
}
static void gifTick() {
    if (!gif.open) return; if (++gifCount % gifSkip) return; std::vector<uint32_t> px; int w, h; croppedPicture(px, w, h); if (w != gifW || h != gifH) { gifToggle(); return; }   // the picture size changed (another filter): stop and save
    gif.frame(px.data(), std::max(2, (int)std::lround(gifSkip * (nes::reg ? 2.0 : 1.6667))));
    if (gif.out.size() > 64u << 20) gifToggle();
}

// ---- menus ------------------------------------------------------------------------------------------------------------------
static void add(HMENU m, UINT id, const wchar_t* t) { AppendMenuW(m, MF_STRING, id, t); }
static HMENU sub(HMENU parent, const wchar_t* t) { HMENU s = CreatePopupMenu(); AppendMenuW(parent, MF_POPUP, (UINT_PTR)s, t); return s; }
static void sep(HMENU m) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); }
static void buildMenu() {
    hMenu = CreateMenu();
    HMENU f = sub(hMenu, L"&File"); add(f, IDM_OPEN, L"&Open...\tCtrl+O"); hRecentMenu = sub(f, L"Recent &games"); sep(f);
    add(f, IDM_SBBIOS, L"Load Study &Box BIOS..."); { HMENU cv = sub(f, L"Study Box &recording (.wav) converter"); add(cv, IDM_W2SB, L"&Convert a .wav recording of a tape to .studybox..."); sep(cv); add(cv, IDM_W2SBCH + 0, L"Data channel: automatic (right, then left)"); add(cv, IDM_W2SBCH + 1, L"Data channel: left (narration on the right)"); add(cv, IDM_W2SBCH + 2, L"Data channel: right (narration on the left)"); sep(cv); add(cv, IDM_W2SBFLAC, L"Store the narration as FLAC (much smaller file)"); add(cv, IDM_W2SBSPLIT, L"Page split length (lead-in bits)..."); sep(cv); add(cv, IDM_TPREP, L"&Prepare a .wav for the converter..."); { HMENU ps = sub(cv, L"Prepare settings"); add(ps, IDM_TPMODE + 0, L"Mode: automatic (fix a recording if a tape signal is found, else build a tape)"); add(ps, IDM_TPMODE + 1, L"Mode: always fix a recording"); add(ps, IDM_TPMODE + 2, L"Mode: always build a tape from a sound"); sep(ps); add(ps, IDM_TPCH + 0, L"Recording data channel: automatic"); add(ps, IDM_TPCH + 1, L"Recording data channel: left"); add(ps, IDM_TPCH + 2, L"Recording data channel: right"); sep(ps); add(ps, IDM_TPLEVEL, L"Fix: level the data channel"); add(ps, IDM_TPEACH, L"Build: play the narration at the start of every page (off: once)"); add(ps, IDM_TPOWN, L"Build: take the pages from my own files (asked each time)"); add(ps, IDM_TPGAP, L"Build: gap between pages..."); add(ps, IDM_TPPAGES, L"Build: number of self-test pages..."); } } add(f, IDM_ANIMCONV, L"Convert a &GIF (+ NSF / .wav) to .nesanim..."); add(f, IDM_FDSBIOS, L"Load FDS &BIOS..."); AppendMenuW(f, MF_STRING, IDM_FDSPATCH, L"Use FlipNES logo on the FDS boot screen"); sep(f);
    hSaveMenu = sub(f, L"&Save state"); hLoadMenu = sub(f, L"&Load state"); HMENU ss = sub(f, L"Select s&lot");
    for (int i = 0; i < NSLOTS; i++) { add(hSaveMenu, IDM_SAVESLOT + i, L"Slot"); add(hLoadMenu, IDM_LOADSLOT + i, L"Slot"); wchar_t b[16]; _snwprintf(b, 16, L"Slot %d", i + 1); add(ss, IDM_SELSLOT + i, b); }
    sep(hSaveMenu); add(hSaveMenu, IDM_STATE_SAVEFILE, L"To file..."); sep(hLoadMenu); add(hLoadMenu, IDM_STATE_LOADFILE, L"From file...");
    add(f, IDM_QSAVE, L"Quick save\tF5"); add(f, IDM_QLOAD, L"Quick load\tF7"); sep(f);
    add(f, IDM_SHOT, L"Save s&creenshot\tF12"); add(f, IDM_GIF, L"Record &GIF\tF9"); HMENU gs = sub(f, L"GIF frame rate"); for (int i = 1; i <= 4; i++) { wchar_t b[48]; _snwprintf(b, 48, L"Every %s frame", i == 1 ? L"" : i == 2 ? L"2nd" : i == 3 ? L"3rd" : L"4th"); add(gs, IDM_GIFSKIP + i, i == 1 ? L"Every frame" : b); }
    add(f, IDM_OPENFOLDER, L"Open data folder"); sep(f); add(f, IDM_EXIT, L"E&xit");
    HMENU e = sub(hMenu, L"&Emulation"); add(e, IDM_PAUSE, L"&Pause\tPause"); add(e, IDM_SOFT, L"&Reset (soft)\tCtrl+R"); add(e, IDM_HARD, L"&Power cycle (hard reset)\tCtrl+Shift+R"); sep(e);
    HMENU sp = sub(e, L"&Speed"); for (int i = 0; i < 6; i++) { wchar_t b[24]; _snwprintf(b, 24, L"%d%%", SPEEDS[i]); add(sp, IDM_SPEED + i, b); } AppendMenuW(sp, MF_STRING | MF_GRAYED, 0, L"(hold Tab for 4x)");
    HMENU rg = sub(e, L"Re&gion"); add(rg, IDM_REGION_NTSC, L"NTSC (60 Hz)"); add(rg, IDM_REGION_PAL, L"PAL (50 Hz)");
    hFdsMenu = sub(e, L"&Disk system (FDS)"); hSbMenu = sub(e, L"&Study Box (tape)"); hAnimMenu = sub(e, L"&Animation (.nesanim)"); hVsMenu = sub(e, L"&Vs. System"); HMENU by = sub(e, L"&Bypass screen limits"); add(by, IDM_BY_SPR, L"No sprite limit (more than 8 per line)"); add(by, IDM_BY_L8, L"Show the left 8 pixels"); add(e, IDM_SWEEP, L"Pulse channel sweep unit"); add(e, IDM_BGPAUSE, L"Pause when the window is not active"); { HMENU rw = sub(e, L"Re&wind (hold R)"); for (int i = 0; i < 5; i++) { wchar_t b[24]; _snwprintf(b, 24, L"%d seconds of history", REWINDS[i]); add(rw, IDM_REWIND + i, i == 0 ? L"Off" : b); } }
    HMENU v = sub(hMenu, L"&Video"); HMENU sc = sub(v, L"&Window size"); for (int i = 1; i <= SCALES; i++) { wchar_t b[16]; _snwprintf(b, 16, L"%dx", i); add(sc, IDM_SCALE + i, b); }
    add(v, IDM_FULLSCREEN, L"&Full screen\tF11"); add(v, IDM_INTSCALE, L"Integer scaling"); add(v, IDM_BILINEAR, L"Smooth scaling (bilinear)");
    HMENU as = sub(v, L"&Aspect ratio"); add(as, IDM_ASPECT + 0, L"Square pixels (1:1)"); add(as, IDM_ASPECT + 1, L"NTSC (8:7 pixels)"); add(as, IDM_ASPECT + 2, L"4:3"); HMENU ov = sub(v, L"&Overscan"); add(ov, IDM_OVERSCAN + 0, L"Shown (full 256x240)"); add(ov, IDM_OVERSCAN + 1, L"Hide top and bottom 8 px"); add(ov, IDM_OVERSCAN + 2, L"Hide all four sides 8 px");
    HMENU fl = sub(v, L"F&ilter"); for (int i = 0; i < filterCount(); i++) add(fl, IDM_FILTER + i, std::wstring(W(FILTERS[i].name)).c_str());
    HMENU pl = sub(v, L"&Palette"); palIds.clear(); palIds.push_back("orig"); add(pl, IDM_PAL, L"FlipNES original");
    { std::string lastG; HMENU g = nullptr; for (size_t i = 0; i < nes::palPresetCount(); i++) { const char *grp, *id, *name; nes::palPresetInfo(i, &grp, &id, &name); if (lastG != grp) { g = sub(pl, W(grp).c_str()); lastG = grp; } palIds.push_back(id); add(g, IDM_PAL + (UINT)palIds.size() - 1, W(name).c_str()); } }
    sep(pl); add(pl, IDM_PALLOAD, L"Load .pal file..."); add(pl, IDM_PALSAVE, L"Save current palette as .pal..."); add(v, IDM_VIDSETTINGS, L"Palette and Flipnote filter &settings..."); add(v, IDM_SHOWFPS, L"Show frame rate");
    HMENU a = sub(hMenu, L"&Audio"); HMENU vo = sub(a, L"&Volume"); for (int i = 0; i < 5; i++) { wchar_t b[16]; _snwprintf(b, 16, L"%d%%", VOLS[i]); add(vo, IDM_VOL + i, b); }
    HMENU la = sub(a, L"&Latency"); const wchar_t* ln[4] = {L"Lowest (30 ms)", L"Low (50 ms)", L"Safe (100 ms)", L"Safest (160 ms)"}; for (int i = 0; i < 4; i++) add(la, IDM_LAT + i, ln[i]);
    HMENU ou = sub(a, L"&Output"); add(ou, IDM_OUTPUT + 0, L"8-bit sound (APU)"); add(ou, IDM_OUTPUT + 2, L"8-bit sound (APU), bitcrushed"); add(ou, IDM_OUTPUT + 3, L"Off"); hMidiMenu = sub(ou, L"MIDI output device (the APU as notes)");
    add(hMidiMenu, IDM_MIDI + 0, L"Windows default synth"); UINT nd = midiOutGetNumDevs(); for (UINT i = 0; i < nd && i < 15; i++) { MIDIOUTCAPSW c; if (midiOutGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) add(hMidiMenu, IDM_MIDI + 1 + i, c.szPname); }
    sep(hMidiMenu); add(hMidiMenu, IDM_OUTPUT + 4, L"MarioNES MIDI");
    HMENU ep = sub(a, L"&EPSM expansion audio"); add(ep, IDM_EPSM + 0, L"Auto (header or $401C-$401F write)"); add(ep, IDM_EPSM + 1, L"Always on"); add(ep, IDM_EPSM + 2, L"Off"); sep(ep); add(ep, IDM_EPSMVOL + 0, L"Volume 100%"); add(ep, IDM_EPSMVOL + 1, L"Volume 200%");
    HMENU i = sub(hMenu, L"&Input"); add(i, IDM_CONTROLS, L"&Configure controllers..."); sep(i); add(i, IDM_OPPOSITES, L"Allow &opposite D-pad directions (Left+Right, Up+Down)");
    HMENU t = sub(hMenu, L"&Tools"); add(t, IDM_CHEATS, L"&Cheats...\tCtrl+K"); add(t, IDM_HEX, L"&Memory viewer / ROM hex editor...\tCtrl+H"); add(t, IDM_PPU, L"&PPU viewer...\tCtrl+T"); add(t, IDM_TILES, L"Tile &editor...\tCtrl+E"); add(t, IDM_ASM, L"&Assembler (6502)...\tCtrl+Shift+A"); sep(t);
    HMENU mv = sub(t, L"&Movie (TAS) playback"); add(mv, IDM_MOVIE_PLAY, L"Play movie from power-on..."); add(mv, IDM_MOVIE_STOP, L"Stop movie"); add(mv, IDM_MOVIE_OFFSET, L"Input offset in frames..."); sep(mv); HMENU tr = sub(mv, L"Power-on RAM"); add(tr, IDM_TASRAM + 0, L"All $00"); add(tr, IDM_TASRAM + 1, L"FCEUX pattern"); add(tr, IDM_TASRAM + 2, L"All $FF");
    HMENU h = sub(hMenu, L"&Help"); add(h, IDM_KEYS, L"&Keyboard shortcuts"); add(h, IDM_ABOUT, L"&About FlipNES");
}
static void checkRange(int first, int count, int sel) { for (int i = 0; i < count; i++) CheckMenuItem(hMenu, first + i, MF_BYCOMMAND | (i == sel ? MF_CHECKED : MF_UNCHECKED)); }
static std::wstring slotLabel(int slot) {
    std::wstring base = L"Slot " + std::to_wstring(slot); if (!romActive()) return base; WIN32_FILE_ATTRIBUTE_DATA fa; if (!GetFileAttributesExW(statePath(slot).c_str(), GetFileExInfoStandard, &fa)) return base + L" - empty";
    FILETIME lf; SYSTEMTIME st; FileTimeToLocalFileTime(&fa.ftLastWriteTime, &lf); FileTimeToSystemTime(&lf, &st); wchar_t b[64]; _snwprintf(b, 64, L" - %04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute); return base + b;
}
// ---- Vs. System ---------------------------------------------------------------------------------------------------
static const int VS_PPU_MENU[10] = {-1, 0, 2, 3, 4, 5, 8, 9, 10, 11};
static std::string vsKey(const char* k) { return std::string(k) + "_" + nes::romId; }
static void saveVs() { if (!nes::vsActive()) return; cfg.set(vsKey("vs_dip"), nes::vsDip()); cfg.set(vsKey("vs_ppu"), nes::vsPpuType()); cfg.set(vsKey("vs_swap"), nes::vsSwapPads() ? 1 : 0); cfg.set(vsKey("vs_reg"), nes::vsRegisterSwap() ? 1 : 0); }
static void loadVsSettings() {      // settings are remembered per game (DIP switches, PPU type, which stick player 1 uses)
    if (!nes::vsActive()) return;
    nes::vsSetSwapStartSelect(cfg.geti("vs_ss", 1) != 0);
    int dip = cfg.geti(vsKey("vs_dip"), -1), ppu = cfg.geti(vsKey("vs_ppu"), -1), sw = cfg.geti(vsKey("vs_swap"), -1);
    int reg = cfg.geti(vsKey("vs_reg"), -1);
    if (dip >= 0) nes::vsSetDip(dip); if (ppu >= 0) nes::vsSetPpuType(ppu); if (sw >= 0) nes::vsSetSwapPads(sw != 0);
    if (reg >= 0 && (reg != 0) != nes::vsRegisterSwap()) { nes::vsSetRegisterSwap(reg != 0); nes::hardReset(); }   // the automatic choice was overridden earlier
}
static void updateVsMenu() {
    while (GetMenuItemCount(hVsMenu) > 0) DeleteMenu(hVsMenu, 0, MF_BYPOSITION);
    if (!nes::vsActive()) { AppendMenuW(hVsMenu, MF_STRING | MF_GRAYED, 0, L"(open a Vs. System game to use this menu)"); return; }
    AppendMenuW(hVsMenu, MF_STRING, IDM_VSCOIN, L"Insert coin, slot 1\t5"); AppendMenuW(hVsMenu, MF_STRING, IDM_VSCOIN + 1, L"Insert coin, slot 2\t6");
    AppendMenuW(hVsMenu, MF_STRING | MF_GRAYED, 0, L"Service button: hold 9"); AppendMenuW(hVsMenu, MF_SEPARATOR, 0, nullptr);
    int dip = nes::vsDip();
    for (int i = 0; i < 8; i++) { wchar_t t[48]; bool on = (dip >> i & 1) != 0; _snwprintf(t, 48, L"DIP switch %d: %ls", i + 1, on ? L"ON" : L"OFF"); AppendMenuW(hVsMenu, MF_STRING | (on ? MF_CHECKED : 0), IDM_VSDIP + i, t); }
    AppendMenuW(hVsMenu, MF_SEPARATOR, 0, nullptr);
    HMENU pm = CreatePopupMenu();
    for (int k = 0; k < 10; k++) {
        std::wstring t = k == 0 ? L"Detected type (" + W(nes::vsPpuName(nes::vsDetectedPpuType())) + L")" : W(nes::vsPpuName(VS_PPU_MENU[k]));
        bool cur = k == 0 ? false : nes::vsPpuType() == VS_PPU_MENU[k];
        AppendMenuW(pm, MF_STRING | (cur ? MF_CHECKED : 0), IDM_VSPPU + k, t.c_str());
    }
    AppendMenuW(hVsMenu, MF_POPUP, (UINT_PTR)pm, (L"Palette / PPU type: " + W(nes::vsPpuName(nes::vsPpuType()))).c_str());
    AppendMenuW(hVsMenu, MF_STRING | (nes::vsSwapPads() ? MF_CHECKED : 0), IDM_VSPADS, L"Player 1 uses the left stick ($4017)");
    AppendMenuW(hVsMenu, MF_STRING | (nes::vsRegisterSwap() ? MF_CHECKED : 0), IDM_VSREG, L"PPU registers swapped ($2000 / $2001, RC2C05 board); restarts the game");
    AppendMenuW(hVsMenu, MF_STRING | (nes::vsSwapStartSelect() ? MF_CHECKED : 0), IDM_VSSS, L"Start works as the Vs. button \"1\" (Select position)");
    if (nes::vsHardware() >= 1 && nes::vsHardware() <= 4) { AppendMenuW(hVsMenu, MF_SEPARATOR, 0, nullptr); AppendMenuW(hVsMenu, MF_STRING | MF_GRAYED, 0, L"This game's protection chip is not emulated"); }
}
static void updateMenus() {
    // recent games
    while (GetMenuItemCount(hRecentMenu) > 0) DeleteMenu(hRecentMenu, 0, MF_BYPOSITION);
    if (recent.empty()) { AppendMenuW(hRecentMenu, MF_STRING | MF_GRAYED, 0, L"(none)"); } else for (size_t i = 0; i < recent.size(); i++) { std::wstring t = L"&" + std::to_wstring((i + 1) % 10) + L"  " + baseName(recent[i], true); AppendMenuW(hRecentMenu, MF_STRING, IDM_RECENT + (UINT)i, t.c_str()); }
    for (int i = 0; i < NSLOTS; i++) { std::wstring l = slotLabel(i + 1); ModifyMenuW(hSaveMenu, IDM_SAVESLOT + i, MF_BYCOMMAND | MF_STRING, IDM_SAVESLOT + i, l.c_str()); ModifyMenuW(hLoadMenu, IDM_LOADSLOT + i, MF_BYCOMMAND | MF_STRING, IDM_LOADSLOT + i, l.c_str()); }
    checkRange(IDM_SELSLOT, NSLOTS, slotSel - 1); checkRange(IDM_SPEED, 6, speedSel); checkRange(IDM_VOL, 5, volSel); checkRange(IDM_LAT, 4, latSel); checkRange(IDM_SCALE + 1, SCALES, scaleSel - 1); checkRange(IDM_ASPECT, 3, aspectSel); checkRange(IDM_OVERSCAN, 3, overscanSel); checkRange(IDM_FILTER, filterCount(), filterIdx);
    { int wc = cfg.geti("w2s_channel", -1); checkRange(IDM_W2SBCH, 3, wc + 1); checkRange(IDM_TPMODE, 3, cfg.geti("tp_mode", 0)); checkRange(IDM_TPCH, 3, cfg.geti("tp_channel", -1) + 1); } checkRange(IDM_REWIND, 5, rewSel); checkRange(IDM_EPSM, 3, cfg.geti("epsm", 0)); checkRange(IDM_EPSMVOL, 2, cfg.geti("epsm_vol", 1) - 1); checkRange(IDM_TASRAM, 3, cfg.geti("tas_ram", 0)); checkRange(IDM_GIFSKIP + 1, 4, gifSkip - 1);
    int ps = 0; for (size_t i = 0; i < palIds.size(); i++) if (palIds[i] == palId) ps = (int)i; checkRange(IDM_PAL, (int)palIds.size(), ps);
    CheckMenuItem(hMenu, IDM_OUTPUT + 0, MF_BYCOMMAND | (outSel == 0 ? MF_CHECKED : MF_UNCHECKED)); CheckMenuItem(hMenu, IDM_OUTPUT + 2, MF_BYCOMMAND | (outSel == 2 ? MF_CHECKED : MF_UNCHECKED)); CheckMenuItem(hMenu, IDM_OUTPUT + 3, MF_BYCOMMAND | (outSel == 3 ? MF_CHECKED : MF_UNCHECKED)); CheckMenuItem(hMenu, IDM_OUTPUT + 4, MF_BYCOMMAND | (outSel == 4 ? MF_CHECKED : MF_UNCHECKED));
    for (int i = 0; i < 16; i++) CheckMenuItem(hMenu, IDM_MIDI + i, MF_BYCOMMAND | (outSel == 1 && midiDev + 1 == i ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hMenu, IDM_PAUSE, MF_BYCOMMAND | (nes::paused ? MF_CHECKED : MF_UNCHECKED)); CheckMenuItem(hMenu, IDM_REGION_NTSC, MF_BYCOMMAND | (nes::reg == 0 ? MF_CHECKED : MF_UNCHECKED)); CheckMenuItem(hMenu, IDM_REGION_PAL, MF_BYCOMMAND | (nes::reg == 1 ? MF_CHECKED : MF_UNCHECKED));
    auto chk = [&](UINT id, bool on) { CheckMenuItem(hMenu, id, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED)); };
    chk(IDM_BY_SPR, cfg.geti("by_spr", 0)); chk(IDM_BY_L8, cfg.geti("by_l8", 0)); chk(IDM_SWEEP, cfg.geti("sweep", 1)); chk(IDM_BGPAUSE, cfg.geti("bg_pause", 1)); chk(IDM_OPPOSITES, input::allowOpposites); chk(IDM_INTSCALE, cfg.geti("int_scale", 0)); chk(IDM_BILINEAR, cfg.geti("bilinear", 0)); chk(IDM_SHOWFPS, fpsShow); chk(IDM_FDSPATCH, cfg.geti("fds_patch", 1)); chk(IDM_W2SBFLAC, cfg.geti("w2s_flac", 1)); chk(IDM_TPLEVEL, cfg.geti("tp_level", 1)); chk(IDM_TPEACH, cfg.geti("tp_each", 1)); chk(IDM_TPOWN, cfg.geti("tp_own", 0)); chk(IDM_GIF, gif.open); chk(IDM_FULLSCREEN, fullscreen);
    // FDS submenu is rebuilt each time
    updateVsMenu();
    while (GetMenuItemCount(hFdsMenu) > 0) DeleteMenu(hFdsMenu, 0, MF_BYPOSITION);
    bool fds = nes::fdsIsActive(); AppendMenuW(hFdsMenu, MF_STRING | (fds ? 0 : MF_GRAYED), IDM_FDSEJECT, L"Eject disk"); AppendMenuW(hFdsMenu, MF_STRING | (fds ? 0 : MF_GRAYED), IDM_FDSFLIP, L"Switch to the next disk side\tCtrl+D");
    if (fds) for (int s = 0; s < nes::fdsSideCount(); s++) { std::wstring t = L"Insert: " + W(nes::fdsSideName(s)); AppendMenuW(hFdsMenu, MF_STRING | (nes::fdsInserted() && nes::fdsCurrentSide() == s ? MF_CHECKED : 0), IDM_FDSSIDE + s, t.c_str()); }
    AppendMenuW(hFdsMenu, MF_SEPARATOR, 0, nullptr); AppendMenuW(hFdsMenu, MF_STRING | (fds ? 0 : MF_GRAYED), IDM_FDSSAVE, L"Save disk image as...");
    while (GetMenuItemCount(hSbMenu) > 0) DeleteMenu(hSbMenu, 0, MF_BYPOSITION);
    { bool sbx = nes::sbIsActive(); auto st = nes::sbStatus(); wchar_t b[160];
      if (sbx) _snwprintf(b, 160, L"Page %d of %d   %d:%02d / %d:%02d%s", st.page + 1, st.pages, (int)st.seconds / 60, (int)st.seconds % 60, (int)st.totalSeconds / 60, (int)st.totalSeconds % 60, st.seeking ? L"   (winding)" : L"");
      else wcscpy(b, nes::sbHasBios() ? L"BIOS loaded - open a .studybox tape" : L"Load the BIOS (File > Load Study Box BIOS), then open a .studybox tape");
      AppendMenuW(hSbMenu, MF_STRING | MF_GRAYED, 0, b); AppendMenuW(hSbMenu, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(hSbMenu, MF_STRING | (sbx ? 0 : MF_GRAYED), IDM_SBREWIND, L"Rewind tape"); AppendMenuW(hSbMenu, MF_STRING | (sbx ? 0 : MF_GRAYED), IDM_SBPREV, L"Wind to previous page"); AppendMenuW(hSbMenu, MF_STRING | (sbx ? 0 : MF_GRAYED), IDM_SBNEXT, L"Wind to next page");
      AppendMenuW(hSbMenu, MF_SEPARATOR, 0, nullptr); int cv = cfg.geti("sb_vol", 50);
      for (int i = 0; i < 4; i++) { wchar_t t[40]; _snwprintf(t, 40, L"Tape audio level %d%%", SBVOLS[i]); AppendMenuW(hSbMenu, MF_STRING | (cv == SBVOLS[i] ? MF_CHECKED : 0), IDM_SBVOL + i, t); } }
    while (GetMenuItemCount(hAnimMenu) > 0) DeleteMenu(hAnimMenu, 0, MF_BYPOSITION);
    { bool an = nes::animIsActive(); auto st = nes::animStatus(); wchar_t b[200];
      if (an) _snwprintf(b, 200, L"Frame %d of %d   %d:%02d / %d:%02d%s%s", st.frame + 1, st.frames, (int)st.seconds / 60, (int)st.seconds % 60, (int)st.totalSeconds / 60, (int)st.totalSeconds % 60, st.hasNsf ? L"   NSF" : L"", st.hasPcm ? L"   PCM" : L"");
      else wcscpy(b, L"Open a .nesanim file (File > Convert a GIF... makes one)");
      AppendMenuW(hAnimMenu, MF_STRING | MF_GRAYED, 0, b); AppendMenuW(hAnimMenu, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(hAnimMenu, MF_STRING | (an ? 0 : MF_GRAYED), IDM_ANIMRESTART, L"Restart the animation"); AppendMenuW(hAnimMenu, MF_STRING | (an ? 0 : MF_GRAYED), IDM_ANIMINFO, L"Information about this animation...");
      AppendMenuW(hAnimMenu, MF_STRING | (cfg.geti("anim_filepal", 1) ? MF_CHECKED : 0), IDM_ANIMPAL, L"Use the palette stored in the file"); AppendMenuW(hAnimMenu, MF_SEPARATOR, 0, nullptr); int cv = cfg.geti("anim_vol", 50);
      for (int i = 0; i < 4; i++) { wchar_t t[40]; _snwprintf(t, 40, L"PCM audio level %d%%", SBVOLS[i]); AppendMenuW(hAnimMenu, MF_STRING | (cv == SBVOLS[i] ? MF_CHECKED : 0), IDM_ANIMVOL + i, t); } }
}
static void fdsInsert(int side) { nes::fdsInsertNow(side); setStatus(L"Inserted " + W(nes::fdsSideName(side)) + L"."); }
static void fdsFlip() {
    if (!nes::fdsIsActive()) return; int n = nes::fdsSideCount(); if (n < 1) return; int next = (nes::fdsCurrentSide() + 1) % n; nes::fdsChangeSide(-1); fdsPendingSide = next; SetTimer(hMain, TID_FDS, 1500, nullptr); setStatus(L"Disk ejected. Inserting " + W(nes::fdsSideName(next)) + L"...");
}

// ---- config -----------------------------------------------------------------------------------------------------------------------
static void loadConfig() {
    cfg.load(cfgPath); scaleSel = std::max(1, std::min(SCALES, cfg.geti("scale", 3))); aspectSel = cfg.geti("aspect", 0); overscanSel = cfg.geti("overscan", 0); filterIdx = filterIndex(cfg.gets("filter", "none").c_str()); palId = cfg.gets("palette", "hw");
    speedSel = cfg.geti("speed", 2); volSel = cfg.geti("volume", 2); latSel = cfg.geti("latency", 2); outSel = cfg.geti("output", 0); midiDev = cfg.geti("midi_dev", -1); fpsShow = cfg.geti("show_fps", 1) != 0; gifSkip = std::max(1, std::min(4, cfg.geti("gif_skip", 2)));
    FN.bri = cfg.geti("fn_bri", 0); FN.con = cfg.geti("fn_con", 0); FN.col = cfg.geti("fn_col", 48); FN.hue = cfg.geti("fn_hue", 0); FN.str = cfg.geti("fn_str", 100); FN.pat = cfg.geti("fn_pat", 1); FN.d3 = cfg.geti("fn_d3", 0) != 0;
    FN.paper = cfg.geti("fn_paper", 0xffffff); FN.k = cfg.geti("fn_k", 0x0e0e0e); FN.r = cfg.geti("fn_r", 0xff2a2a); FN.b = cfg.geti("fn_b", 0x0a39ff); FN.g = cfg.geti("fn_g", 0x14a83a); FN.y = cfg.geti("fn_y", 0xffd21f); FN.clean();
    speedSel = std::max(0, std::min(5, speedSel)); volSel = std::max(0, std::min(4, volSel)); latSel = std::max(0, std::min(3, latSel)); outSel = std::max(0, std::min(4, outSel));
    recent.clear(); for (int i = 0; i < 10; i++) { std::string r = cfg.gets("recent" + std::to_string(i)); if (!r.empty()) recent.push_back(W(r)); }
    rewSel = std::max(0, std::min(4, cfg.geti("rewind", 2))); rewinder::setLimitSeconds(REWINDS[rewSel]);
    input::load(cfg);
}
static void saveWinPos() {
    if (fullscreen || !hMain || IsIconic(hMain)) return; RECT r;
    if (GetWindowRect(hMain, &r)) { cfg.set("win_x", r.left); cfg.set("win_y", r.top); }
}
static void saveConfig() {
    cfg.set("scale", scaleSel); cfg.set("aspect", aspectSel); cfg.set("overscan", overscanSel); cfg.sets("filter", FILTERS[filterIdx].id); cfg.sets("palette", palId); cfg.set("speed", speedSel); cfg.set("volume", volSel); cfg.set("latency", latSel); cfg.set("output", outSel); cfg.set("midi_dev", midiDev);
    cfg.set("show_fps", fpsShow ? 1 : 0); cfg.set("gif_skip", gifSkip); cfg.set("region", nes::reg); for (int i = 0; i < 10; i++) cfg.sets("recent" + std::to_string(i), i < (int)recent.size() ? U8(recent[i]) : ""); input::save(cfg);
    cfg.set("rewind", rewSel);
    if (IsWindow(hMain)) saveWinPos();   // normally already stored in WM_DESTROY: the window no longer exists when this runs at exit
    cfg.save(cfgPath);
}

// ---- command dispatch ---------------------------------------------------------------------------------------------------------------------
static void doCommand(int id) {
    if (id >= IDM_RECENT && id < IDM_RECENT + 10) { size_t i = id - IDM_RECENT; if (i < recent.size()) { std::wstring p = recent[i]; if (!openGame(p)) { recent.erase(recent.begin() + i); } } return; }
    if (id >= IDM_SAVESLOT && id < IDM_SAVESLOT + NSLOTS) { quickState(true, id - IDM_SAVESLOT + 1); return; }
    if (id >= IDM_LOADSLOT && id < IDM_LOADSLOT + NSLOTS) { quickState(false, id - IDM_LOADSLOT + 1); return; }
    if (id >= IDM_SELSLOT && id < IDM_SELSLOT + NSLOTS) { slotSel = id - IDM_SELSLOT + 1; setStatus(L"Slot " + std::to_wstring(slotSel) + L" selected."); return; }
    if (id > IDM_SCALE && id <= IDM_SCALE + SCALES) { scaleSel = id - IDM_SCALE; resizeToScale(scaleSel); return; }
    if (id >= IDM_ASPECT && id < IDM_ASPECT + 3) { aspectSel = id - IDM_ASPECT; resizeToScale(scaleSel); InvalidateRect(hMain, nullptr, TRUE); return; }
    if (id >= IDM_OVERSCAN && id < IDM_OVERSCAN + 3) { overscanSel = id - IDM_OVERSCAN; resizeToScale(scaleSel); repaintNow(); return; }
    if (id >= IDM_FILTER && id < IDM_FILTER + filterCount()) { filterIdx = id - IDM_FILTER; repaintNow(); return; }
    if (id >= IDM_PAL && id < IDM_PAL + (int)palIds.size()) { palId = palIds[id - IDM_PAL]; applyPalette(); return; }
    if (id >= IDM_VSCOIN && id < IDM_VSCOIN + 2) { nes::vsInsertCoin(id - IDM_VSCOIN); return; }
    if (id >= IDM_VSDIP && id < IDM_VSDIP + 8) { nes::vsSetDip(nes::vsDip() ^ (1 << (id - IDM_VSDIP))); saveVs(); return; }
    if (id >= IDM_VSPPU && id < IDM_VSPPU + 10) { nes::vsSetPpuType(VS_PPU_MENU[id - IDM_VSPPU]); saveVs(); repaintNow(); return; }
    if (id == IDM_VSREG) { nes::vsSetRegisterSwap(!nes::vsRegisterSwap()); saveVs(); nes::hardReset(); return; }
    if (id == IDM_VSPADS) { nes::vsSetSwapPads(!nes::vsSwapPads()); saveVs(); return; }
    if (id == IDM_VSSS) { nes::vsSetSwapStartSelect(!nes::vsSwapStartSelect()); cfg.set("vs_ss", nes::vsSwapStartSelect() ? 1 : 0); return; }
    if (id >= IDM_SPEED && id < IDM_SPEED + 6) { speedSel = id - IDM_SPEED; cfg.set("speed", speedSel); return; }
    if (id >= IDM_VOL && id < IDM_VOL + 5) { volSel = id - IDM_VOL; audio::setVolume(VOLS[volSel] / 100.0); return; }
    if (id >= IDM_LAT && id < IDM_LAT + 4) { latSel = id - IDM_LAT; startAudio(); return; }
    if (id >= IDM_MIDI && id < IDM_MIDI + 16) { midiDev = id - IDM_MIDI - 1; outSel = 1; midiOpen(); applyOptions(); setStatus(L"The APU now plays through a MIDI device."); return; }
    if (id == IDM_OUTPUT + 0 || id == IDM_OUTPUT + 2 || id == IDM_OUTPUT + 3 || id == IDM_OUTPUT + 4) { outSel = id - IDM_OUTPUT; midiOpen(); applyOptions(); if (outSel == 4) setStatus(hmo ? L"MarioNES MIDI: the APU plays through the Windows default MIDI synth." : L"MarioNES MIDI: could not open the Windows MIDI synth."); return; }
    if (id >= IDM_EPSM && id < IDM_EPSM + 3) { cfg.set("epsm", id - IDM_EPSM); applyOptions(); return; }
    if (id >= IDM_EPSMVOL && id < IDM_EPSMVOL + 2) { cfg.set("epsm_vol", id - IDM_EPSMVOL + 1); applyOptions(); return; }
    if (id >= IDM_TASRAM && id < IDM_TASRAM + 3) { cfg.set("tas_ram", id - IDM_TASRAM); applyOptions(); return; }
    if (id >= IDM_REWIND && id < IDM_REWIND + 5) { rewSel = id - IDM_REWIND; rewinder::setLimitSeconds(REWINDS[rewSel]); setStatus(rewSel ? L"Rewind on: hold R to go back." : L"Rewind off."); return; }
    if (id >= IDM_GIFSKIP + 1 && id <= IDM_GIFSKIP + 4) { gifSkip = id - IDM_GIFSKIP; return; }
    if (id >= IDM_FDSSIDE && id < IDM_FDSSIDE + 16) { fdsInsert(id - IDM_FDSSIDE); return; }
    if (id >= IDM_TPMODE && id < IDM_TPMODE + 3) { cfg.set("tp_mode", (int)(id - IDM_TPMODE)); return; }
    if (id >= IDM_TPCH && id < IDM_TPCH + 3) { cfg.set("tp_channel", (int)(id - IDM_TPCH) - 1); return; }
    if (id >= IDM_W2SBCH && id < IDM_W2SBCH + 3) { cfg.set("w2s_channel", (int)(id - IDM_W2SBCH) - 1); return; }
    if (id >= IDM_ANIMVOL && id < IDM_ANIMVOL + 4) { cfg.set("anim_vol", SBVOLS[id - IDM_ANIMVOL]); nes::animSetVolume(SBVOLS[id - IDM_ANIMVOL] / 100.0); return; }
    if (id >= IDM_SBVOL && id < IDM_SBVOL + 4) { cfg.set("sb_vol", SBVOLS[id - IDM_SBVOL]); nes::sbSetVolume(SBVOLS[id - IDM_SBVOL] / 100.0); return; }
    std::wstring p;
    switch (id) {
        case IDM_OPEN: if (pickFile(false, L"NES / FDS / Study Box / animation (*.nes;*.fds;*.studybox;*.nesanim;*.zip)\0*.nes;*.fds;*.studybox;*.nesanim;*.zip;*.unf\0Study Box tape recording to convert (*.wav)\0*.wav\0Animated GIF or NSF tune to convert to .nesanim (*.gif;*.nsf)\0*.gif;*.nsf\0All files\0*.*\0", L"nes", p)) openGame(p); break;
        case IDM_EXIT: DestroyWindow(hMain); break;
        case IDM_FDSBIOS: if (pickFile(false, L"FDS BIOS (disksys.rom)\0*.rom;*.bin;*.nes\0All files\0*.*\0", L"rom", p)) if (loadFdsBios(p, false) && !pendingFds.empty()) { std::wstring q = pendingFds; pendingFds.clear(); openGame(q); } break;
        case IDM_SBBIOS: if (pickFile(false, L"Study Box BIOS (StudyBox.bin)\0*.bin;*.rom;*.nes\0All files\0*.*\0", L"bin", p)) if (loadStudyBios(p, false) && !pendingStudy.empty()) { std::wstring q = pendingStudy; pendingStudy.clear(); openGame(q); } break;
        case IDM_ANIMCONV: convertAnimationFiles(tools::AnimPrefill()); break;
        case IDM_ANIMRESTART: nes::animRestart(); audio::clear(); setStatus(L"Animation restarted."); break;
        case IDM_ANIMINFO: if (nes::animIsActive()) msgBox(W(nes::animInfo()), MB_ICONINFORMATION); break;
        case IDM_ANIMPAL: cfg.set("anim_filepal", cfg.geti("anim_filepal", 1) ? 0 : 1); if (nes::animIsActive()) applyAnimPalette(); break;
        case IDM_W2SB: if (pickFile(false, L"Study Box tape recording (*.wav)\0*.wav\0All files\0*.*\0", L"wav", p)) convertWavRecording(p); break;
        case IDM_TPREP: if (pickFile(false, L"Sound or tape recording (*.wav)\0*.wav\0All files\0*.*\0", L"wav", p)) prepareWavRecording(p); break;
        case IDM_TPLEVEL: cfg.set("tp_level", cfg.geti("tp_level", 1) ? 0 : 1); break;
        case IDM_TPEACH: cfg.set("tp_each", cfg.geti("tp_each", 1) ? 0 : 1); break;
        case IDM_TPOWN: cfg.set("tp_own", cfg.geti("tp_own", 0) ? 0 : 1); break;
        case IDM_TPGAP: { double v = cfg.getd("tp_gap", 0.25); if (tools::promptNumber(hMain, L"Gap between pages", L"Seconds of silence between two pages when a tape is built:", v)) cfg.setd("tp_gap", std::max(0.0, std::min(30.0, v))); } break;
        case IDM_TPPAGES: { double v = cfg.geti("tp_pages", 6); if (tools::promptNumber(hMain, L"Self-test pages", L"How many self-test pages to put on a built tape (the synthetic test BIOS reads 6, at most 12):", v)) cfg.set("tp_pages", (int)std::max(1.0, std::min(12.0, v))); } break;
        case IDM_W2SBFLAC: cfg.set("w2s_flac", cfg.geti("w2s_flac", 1) ? 0 : 1); break;
        case IDM_W2SBSPLIT: { double v = cfg.getd("w2s_split", 1500); if (tools::promptNumber(hMain, L"Page split length", L"A run of at least this many 0 bits (4800 per second) starts a new page. Raise it if pages come out too short, lower it if separate pages are merged:", v)) cfg.set("w2s_split", (int)std::max(50.0, std::min(100000.0, v))); } break;
        case IDM_SBREWIND: if (nes::sbIsActive()) { nes::sbRewindTape(); setStatus(L"Tape rewound to the start."); } break;
        case IDM_SBNEXT: case IDM_SBPREV: if (nes::sbIsActive()) { auto st = nes::sbStatus(); int pg = st.page + (id == IDM_SBNEXT ? 1 : -1); if (pg < 0) pg = 0; if (pg >= st.pages) { setStatus(L"That is the last page of the tape."); break; } nes::sbSeekPage(pg); setStatus(L"Tape moving to page " + std::to_wstring(pg + 1) + L"."); } break;
        case IDM_FDSPATCH: cfg.set("fds_patch", cfg.geti("fds_patch", 1) ? 0 : 1); setStatus(L"The setting applies the next time the BIOS is loaded (File > Load FDS BIOS)."); break;
        case IDM_FDSEJECT: if (nes::fdsIsActive()) { nes::fdsChangeSide(-1); setStatus(L"Disk ejected."); } break;
        case IDM_FDSFLIP: fdsFlip(); break;
        case IDM_FDSSAVE: if (nes::fdsIsActive() && pickFile(true, L"FDS disk image (*.fds)\0*.fds\0", L"fds", p, baseName(romPath, false) + L".fds")) { bool lost; auto d = nes::fdsSaveDisk(lost); if (writeFile(p, d.data(), d.size())) setStatus(lost ? L"Disk saved, but one side could not be read back and was kept as it was loaded." : L"Disk image saved."); else setStatus(L"Could not write the disk image."); } break;
        case IDM_STATE_SAVEFILE: if (romActive() && pickFile(true, L"FlipNES state (*.fns)\0*.fns\0", L"fns", p, safeName() + L".fns")) { auto d = nes::saveState(); setStatus(writeFile(p, d.data(), d.size()) ? L"State saved." : L"Could not write the file."); } break;
        case IDM_STATE_LOADFILE: if (romActive() && pickFile(false, L"FlipNES state (*.fns)\0*.fns\0", L"fns", p)) { std::vector<uint8_t> d; std::string e; if (!readFile(p, d)) setStatus(L"Could not read the file."); else if (nes::loadState(d.data(), d.size(), e)) { setStatus(L"State loaded."); audio::clear(); } else setStatus(L"State not loaded: " + W(e)); } break;
        case IDM_QSAVE: quickState(true, slotSel); break;
        case IDM_QLOAD: quickState(false, slotSel); break;
        case IDM_SHOT: screenshot(); break;
        case IDM_GIF: gifToggle(); break;
        case IDM_OPENFOLDER: ShellExecuteW(hMain, L"open", dataDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
        case IDM_PAUSE: if (romActive()) { nes::paused = !nes::paused; audio::clear(); updateTitle(); } break;
        case IDM_SOFT: if (romActive()) { nes::softReset(); audio::clear(); setStatus(L"Reset."); } break;
        case IDM_HARD: if (romActive()) { saveBattery(); nes::hardReset(); loadBattery(); audio::clear(); setStatus(L"Power cycled."); } break;
        case IDM_REGION_NTSC: case IDM_REGION_PAL: nes::setRegion(id == IDM_REGION_PAL ? 1 : 0); cfg.set("region", nes::reg); setStatus(nes::reg ? L"PAL (50 Hz)." : L"NTSC (60 Hz)."); break;
        case IDM_BY_SPR: cfg.set("by_spr", cfg.geti("by_spr", 0) ? 0 : 1); applyOptions(); break;
        case IDM_BY_L8: cfg.set("by_l8", cfg.geti("by_l8", 0) ? 0 : 1); applyOptions(); break;
        case IDM_SWEEP: cfg.set("sweep", cfg.geti("sweep", 1) ? 0 : 1); applyOptions(); break;
        case IDM_BGPAUSE: cfg.set("bg_pause", cfg.geti("bg_pause", 1) ? 0 : 1); break;
        case IDM_FULLSCREEN: toggleFullscreen(); break;
        case IDM_INTSCALE: cfg.set("int_scale", cfg.geti("int_scale", 0) ? 0 : 1); InvalidateRect(hMain, nullptr, TRUE); break;
        case IDM_BILINEAR: cfg.set("bilinear", cfg.geti("bilinear", 0) ? 0 : 1); InvalidateRect(hMain, nullptr, TRUE); break;
        case IDM_SHOWFPS: fpsShow = !fpsShow; if (!fpsShow) setPart(2, L""); break;
        case IDM_PALLOAD: if (pickFile(false, L"Palette (*.pal)\0*.pal\0All files\0*.*\0", L"pal", p)) { std::vector<uint8_t> d; if (readFile(p, d) && d.size() >= 192) { uint32_t rgb[64]; for (int i = 0; i < 64; i++) rgb[i] = d[i * 3] << 16 | d[i * 3 + 1] << 8 | d[i * 3 + 2]; nes::setPaletteRGB(rgb); palId = "custom"; nes::repaintFromIndices(); repaintNow(); setStatus(L"Palette loaded."); } else setStatus(L"That is not a 192 byte .pal file."); } break;
        case IDM_PALSAVE: if (pickFile(true, L"Palette (*.pal)\0*.pal\0", L"pal", p, L"flipnes.pal")) { uint8_t d[192]; for (int i = 0; i < 64; i++) { uint32_t c = nes::PAL[i]; d[i * 3] = c & 255; d[i * 3 + 1] = c >> 8 & 255; d[i * 3 + 2] = c >> 16 & 255; } setStatus(writeFile(p, d, 192) ? L"Palette saved." : L"Could not write the file."); } break;
        case IDM_VIDSETTINGS: tools::showVideoSettings(hMain); break;
        case IDM_CHEATS: tools::showCheats(hMain); break;
        case IDM_HEX: if (romActive()) tools::showHex(hMain); else setStatus(L"Load a game first."); break;
        case IDM_PPU: if (romActive()) tools::showPpu(hMain); else setStatus(L"Load a game first."); break;
        case IDM_TILES: if (romActive()) tools::showTiles(hMain); else setStatus(L"Load a game first."); break;
        case IDM_ASM: if (romActive()) tools::showAssembler(hMain); else setStatus(L"Load a game first."); break;
        case IDM_CONTROLS: input::showConfig(hMain); break;
        case IDM_OPPOSITES: input::allowOpposites = !input::allowOpposites; cfg.set("allow_opposite_dpad", input::allowOpposites ? 1 : 0); setStatus(input::allowOpposites ? L"Opposite D-pad directions are now allowed." : L"Opposite D-pad directions are now blocked."); break;
        case IDM_MOVIE_PLAY: if (pickFile(false, L"Movies (*.fm2;*.fm3;*.bk2;*.r08)\0*.fm2;*.fm3;*.bk2;*.r08\0All files\0*.*\0", L"fm2", p)) loadMovieData(p); break;
        case IDM_MOVIE_STOP: nes::movieStop(false); setStatus(L"Movie stopped. You have control."); break;
        case IDM_MOVIE_OFFSET: { double v = cfg.getd("tas_offset", -2.5); if (tools::promptNumber(hMain, L"Movie input offset", L"Frames (negative = input is applied earlier; fractions allowed):", v)) { cfg.setd("tas_offset", v); nes::tasOffset = v; } break; }
        case IDM_KEYS: msgBox(L"Ctrl+O  open a game\nCtrl+R  reset    Ctrl+Shift+R  power cycle\nPause / Ctrl+P  pause\nF5 / F7  quick save / load (slot chosen in File > Select slot)\nTab (hold)  fast forward x4\nF11 / Alt+Enter  full screen (Esc leaves it)\nF12  screenshot    F9  record GIF\nCtrl+K  cheats    Ctrl+H  memory viewer    Ctrl+T  PPU viewer    Ctrl+E  tile editor    Ctrl+Shift+A  assembler\nCtrl+D  switch FDS disk side\nHold R  rewind (Emulation > Rewind sets the length)\nVs. System games:  5 / 6  insert coin 1 / 2,  hold 9  service button (DIP switches: Options > Vs. System)\n\nDefault pad 1: arrows, Z = B, X = A, Shift = Select, Enter = Start.\nDefault pad 2: W/A/S/D, F = B, G = A, T = Start, Y = Select.\nChange them in Input > Configure controllers.", MB_ICONINFORMATION); break;
        case IDM_ABOUT: msgBox(std::wstring(L"FlipNES ") + APP_VERSION + L"\n\nA native Windows port of the FlipNES emulator: the cycle-level CPU, PPU and APU core, the mappers (0, 1, 2, 3, 4, 5, 63, 90 ported; about 157 more through the generic mapper engine, see the README), the Famicom Disk System and EPSM audio are translated from the original JavaScript and checked against it frame by frame.\n\nData folder: " + dataDir, MB_ICONINFORMATION); break;
    }
}

// ---- window procedure --------------------------------------------------------------------------------------------------------------------
static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE: {
            hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, h, (HMENU)1, hInst, nullptr);
            RECT sr; GetWindowRect(hStatus, &sr); statusH = std::max(18, (int)(sr.bottom - sr.top)); DragAcceptFiles(h, TRUE); return 0;
        }
        case WM_SIZE: if (hStatus) { SendMessageW(hStatus, WM_SIZE, 0, 0); updateStatusParts(); } InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); drawFrame(dc); EndPaint(h, &ps); return 0; }
        case WM_INITMENUPOPUP: updateMenus(); return 0;
        case WM_ENTERMENULOOP: case WM_ENTERSIZEMOVE: modalLoop = true; audio::setMuted(true); return 0;
        case WM_EXITMENULOOP: case WM_EXITSIZEMOVE: modalLoop = false; audio::setMuted(false); audio::clear(); return 0;
        case WM_SYSCOMMAND: if ((w & 0xFFF0) == SC_KEYMENU && l == 0) return 0; break;   // Alt alone must not freeze the game (it can be a controller button)
        case WM_COMMAND: if (!l || LOWORD(w) >= 100) doCommand(LOWORD(w)); return 0;
        case WM_KEYDOWN:
            if (w == VK_ESCAPE && fullscreen) toggleFullscreen();
            else if ((w == '5' || w == '6') && !(l & (1 << 30)) && nes::vsActive()) nes::vsInsertCoin(w == '6' ? 1 : 0);   // Vs. System coin slots 1 and 2
            return 0;
        case WM_LBUTTONDBLCLK: toggleFullscreen(); return 0;
        case WM_SETCURSOR: if (fullscreen && LOWORD(l) == HTCLIENT) { SetCursor(nullptr); return TRUE; } break;
        case WM_DROPFILES: {
            wchar_t p[MAX_PATH]; if (DragQueryFileW((HDROP)w, 0, p, MAX_PATH)) {
                std::wstring e = extOf(p);
                if (e == L".fm2" || e == L".fm3" || e == L".bk2" || e == L".r08") loadMovieData(p);
                else if (e == L".fns") { std::vector<uint8_t> d; std::string er; if (readFile(p, d) && nes::loadState(d.data(), d.size(), er)) setStatus(L"State loaded."); else setStatus(L"State not loaded: " + W(er)); }
                else if (e == L".pal") { std::vector<uint8_t> d; if (readFile(p, d) && d.size() >= 192) { uint32_t rgb[64]; for (int i = 0; i < 64; i++) rgb[i] = d[i * 3] << 16 | d[i * 3 + 1] << 8 | d[i * 3 + 2]; nes::setPaletteRGB(rgb); palId = "custom"; nes::repaintFromIndices(); repaintNow(); } }
                else openGame(p);
            } DragFinish((HDROP)w); return 0;
        }
        case WM_TIMER:
            if (w == TID_FDS) { KillTimer(h, TID_FDS); if (fdsPendingSide >= 0) { fdsInsert(fdsPendingSide); fdsPendingSide = -1; } }
            return 0;
        case WM_ACTIVATEAPP: if (!w) { nes::keys = nes::keys2 = 0; } return 0;
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: saveWinPos(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- main ---------------------------------------------------------------------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE hi, HINSTANCE, LPSTR, int nShow) {
    hInst = hi; INITCOMMONCONTROLSEX ic = {sizeof ic, ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic); timeBeginPeriod(1);
    initDataDir(); input::init(); loadConfig();
    nes::hooks.msg = [](const char* s) { setStatus(W(s)); }; nes::hooks.audio = [](const float* a, int n) { if (n < 0 || !rewinding) audio::push(a, n); }; nes::hooks.midi = midiSend; nes::hooks.input = liveInput;
    nes::init(); nes::setRegion(cfg.geti("region", 0)); applyOptions();
    { std::string bios = cfg.gets("fds_bios"); if (!bios.empty()) loadFdsBios(W(bios), true); }
    { std::string bios = cfg.gets("sb_bios"); if (!bios.empty()) loadStudyBios(W(bios), true); }
    WNDCLASSEXW wc = {sizeof wc}; wc.style = CS_DBLCLKS; wc.lpfnWndProc = wndProc; wc.hInstance = hi; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); wc.lpszClassName = L"FlipNESMain"; wc.hIcon = LoadIcon(hi, MAKEINTRESOURCE(1)); wc.hIconSm = wc.hIcon; RegisterClassExW(&wc);
    buildMenu(); static ACCEL ac[] = {
        {FVIRTKEY | FCONTROL, 'O', IDM_OPEN}, {FVIRTKEY | FCONTROL, 'R', IDM_SOFT}, {FVIRTKEY | FCONTROL | FSHIFT, 'R', IDM_HARD}, {FVIRTKEY, VK_F5, IDM_QSAVE}, {FVIRTKEY, VK_F7, IDM_QLOAD}, {FVIRTKEY, VK_F11, IDM_FULLSCREEN}, {FVIRTKEY | FALT, VK_RETURN, IDM_FULLSCREEN},
        {FVIRTKEY, VK_F12, IDM_SHOT}, {FVIRTKEY, VK_F9, IDM_GIF}, {FVIRTKEY, VK_PAUSE, IDM_PAUSE}, {FVIRTKEY | FCONTROL, 'P', IDM_PAUSE}, {FVIRTKEY | FCONTROL, 'H', IDM_HEX}, {FVIRTKEY | FCONTROL | FSHIFT, 'A', IDM_ASM}, {FVIRTKEY | FCONTROL, 'T', IDM_PPU}, {FVIRTKEY | FCONTROL, 'E', IDM_TILES}, {FVIRTKEY | FCONTROL, 'K', IDM_CHEATS}, {FVIRTKEY | FCONTROL, 'D', IDM_FDSFLIP}};
    hAccel = CreateAcceleratorTableW(ac, (int)(sizeof ac / sizeof ac[0]));
    int startX = cfg.geti("win_x", CW_USEDEFAULT), startY = cfg.geti("win_y", CW_USEDEFAULT);
    { POINT pt = {startX + 60, startY + 20}; if (startX == CW_USEDEFAULT || startY == CW_USEDEFAULT || !MonitorFromPoint(pt, MONITOR_DEFAULTTONULL)) startX = startY = CW_USEDEFAULT; }   // a saved position that is off every screen would hide the window
    hMain = CreateWindowExW(0, L"FlipNESMain", L"FlipNES", WS_OVERLAPPEDWINDOW, startX, startY, 800, 600, nullptr, hMenu, hi, nullptr);
    palId = palId.empty() ? "hw" : palId; if (palId != "custom") nes::palPresetApply(palId.c_str(), cfg.geti("pal_tint", 56), cfg.geti("pal_hue", 72));
    startAudio(); midiOpen(); resizeToScale(scaleSel); ShowWindow(hMain, nShow); updateTitle(); setStatus(L"Ready. Open a game with File > Open, or drop one on the window."); midiOpen();
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc); if (argc > 1) { std::wstring a = argv[1]; std::wstring e = extOf(a); if (e == L".fm2" || e == L".bk2") {} else openGame(a); if (argc > 2) loadMovieData(argv[2]); } if (argv) LocalFree(argv);
    QueryPerformanceFrequency(&qpcFreq); LARGE_INTEGER last; QueryPerformanceCounter(&last); fpsT0 = last; double acc = 0; DWORD lastSave = GetTickCount(); bool quit = false;
    while (!quit) {
        MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) { quit = true; break; } if (!TranslateAcceleratorW(hMain, hAccel, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
        if (quit) break;
        LARGE_INTEGER now; QueryPerformanceCounter(&now); double dt = (double)(now.QuadPart - last.QuadPart) * 1000.0 / qpcFreq.QuadPart; last = now; if (dt > 100) dt = 100;
        bool fg = GetForegroundWindow() == hMain || (GetForegroundWindow() && GetWindow(GetForegroundWindow(), GW_OWNER) == hMain);
        bool bgPause = cfg.geti("bg_pause", 1) && !fg; if (bgPause != inBackground) { inBackground = bgPause; audio::clear(); }
        bool active = romActive() && !nes::paused && !modalLoop && !inBackground && !IsIconic(hMain);
        if (active) {
            bool tab = fg && (GetAsyncKeyState(VK_TAB) & 0x8000); double mul = SPEEDS[speedSel] / 100.0 * (tab ? 4 : 1); nes::ffw = mul > 1.0; acc += dt * mul; int ran = 0, maxFrames = mul > 1.5 ? 12 : 3;
            while (acc >= nes::FT && ran < maxFrames) {
                bool kbOK = fg && GetForegroundWindow() == hMain;
                bool rew = kbOK && rewinder::limitSeconds() > 0 && !nes::movieActive() && (GetAsyncKeyState('R') & 0x8000) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000);
                if (rew != rewinding) { rewinding = rew; audio::clear(); if (!rew) setPart(3, L""); }
                if (rew) { nes::keys = nes::keys2 = 0; rewinder::step(REWIND_STEP); wchar_t rb[48]; _snwprintf(rb, 48, L"REWIND  %.1f s", rewinder::seconds()); setPart(3, rb); }
                liveKbOK = kbOK && !rew;
                if (!rew) { rewinder::capture(); nes::keys = input::poll(0, kbOK); nes::keys2 = input::poll(1, kbOK); }
                nes::runFrame(); acc -= nes::FT; ran++; fpsFrames++; gifTick(); tools::tick(); if (nes::hasBattery) batteryDirty = true;
            }
            if (acc > nes::FT * 3) acc = 0;
            if (ran) { renderFrame(); present(); }
            if (nes::movieActive()) setPart(3, W(nes::movieStatus()));
        } else { acc = 0; if (!romActive()) {} }
        double el = (double)(now.QuadPart - fpsT0.QuadPart) / qpcFreq.QuadPart;
        if (el >= 1.0) { fpsVal = fpsFrames / el; fpsFrames = 0; fpsT0 = now; if (fpsShow && romActive() && active) { wchar_t b[32]; _snwprintf(b, 32, L"%.1f fps", fpsVal); setPart(2, b); } else if (!active) setPart(2, nes::paused ? L"paused" : L""); setPart(1, romActive() ? std::wstring(nes::reg ? L"PAL" : L"NTSC") + (nes::animIsActive() ? std::wstring(L"  animation") : L"  mapper " + std::to_wstring(nes::mapper)) : L""); if (!nes::movieActive() && romActive()) setPart(3, L""); }
        if (statusUntil && GetTickCount() > statusUntil) { statusUntil = 0; SendMessageW(hStatus, SB_SETTEXTW, 0, (LPARAM)L""); }
        if (batteryDirty && GetTickCount() - lastSave > 30000) { saveBattery(); lastSave = GetTickCount(); }
        MsgWaitForMultipleObjectsEx(0, nullptr, active ? 1 : 15, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    saveBattery(); saveConfig(); gif.open = false; midiClose(); audio::stop(); tools::closeAll(); timeEndPeriod(1); return 0;
}
