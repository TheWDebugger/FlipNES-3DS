// Windows front end for the .nesanim converter (src/nesanim_conv.cpp): one dialog where you pick the GIF, an optional NSF tune and/or .wav,
// the palette (detected automatically by default), and how the picture and audio loop. The conversion itself runs on a worker thread.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "app.h"
#include "convutil.h"
#include "../nesanim_conv.h"
#include <commdlg.h>
#include <algorithm>
#include <cwchar>

namespace tools {
namespace {

enum { IDC_GIF = 300, IDC_GIFB, IDC_NSF, IDC_NSFB, IDC_NSFX, IDC_SONG, IDC_WAV, IDC_WAVB, IDC_WAVX, IDC_FLAC, IDC_NORM, IDC_PAL, IDC_FIT, IDC_LOOP, IDC_LMODE, IDC_TITLE, IDC_DETECT, IDC_CONVERT, IDC_LOG };

struct St {
    HWND h = nullptr; bool done = false, open = false; std::wstring outPath, gif, nsf, wav;
    std::vector<nanimconv::PaletteCand> cands;
};

const int FITS[4] = {nanimconv::FIT_FIT, nanimconv::FIT_STRETCH, nanimconv::FIT_CENTER, nanimconv::FIT_REJECT};
const int LOOPS[3] = {0, -1, 1};            // forever, as the GIF says, once

std::wstring crlf(const std::string& s) { std::wstring w = W(s), o; for (wchar_t c : w) { if (c == L'\n') o += L'\r'; o += c; } return o; }
std::wstring getText(HWND h, int id) { wchar_t b[1024] = L""; GetWindowTextW(GetDlgItem(h, id), b, 1024); return b; }
void setText(HWND h, int id, const std::wstring& t) { SetWindowTextW(GetDlgItem(h, id), t.c_str()); }
int sel(HWND h, int id) { return (int)SendMessageW(GetDlgItem(h, id), CB_GETCURSEL, 0, 0); }
bool checked(HWND h, int id) { return SendMessageW(GetDlgItem(h, id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
void addItem(HWND h, int id, const std::wstring& t) { SendMessageW(GetDlgItem(h, id), CB_ADDSTRING, 0, (LPARAM)t.c_str()); }

bool pickOpen(HWND owner, const wchar_t* filter, const wchar_t* title, std::wstring& out) {
    wchar_t path[MAX_PATH] = L""; if (!out.empty()) wcsncpy(path, out.c_str(), MAX_PATH - 1);
    OPENFILENAMEW of = {sizeof of}; of.hwndOwner = owner; of.lpstrFilter = filter; of.lpstrFile = path; of.nMaxFile = MAX_PATH; of.lpstrTitle = title; of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&of)) return false; out = path; return true;
}

void setLog(St& s, const std::string& t) { setText(s.h, IDC_LOG, crlf(t)); }

void saveSettings(St& s) {
    cfg.set("anim_fit", sel(s.h, IDC_FIT)); cfg.set("anim_loop", sel(s.h, IDC_LOOP)); cfg.set("anim_lmode", sel(s.h, IDC_LMODE));
    cfg.set("anim_flac", checked(s.h, IDC_FLAC) ? 1 : 0); cfg.set("anim_norm", checked(s.h, IDC_NORM) ? 1 : 0);
    int p = sel(s.h, IDC_PAL); cfg.sets("anim_pal", p <= 0 || p > (int)s.cands.size() ? "" : s.cands[p - 1].id);
}

void doDetect(St& s) {
    if (s.gif.empty()) { MessageBoxW(s.h, L"Choose the GIF first.", L"Palette detector", MB_OK | MB_ICONINFORMATION); return; }
    std::vector<uint8_t> gif; if (!readFile(s.gif, gif)) { MessageBoxW(s.h, (L"Could not read " + s.gif).c_str(), L"Palette detector", MB_OK | MB_ICONERROR); return; }
    Prog prog; nanimconv::Detection det;
    if (!runWithProgress(s.h, L"Detecting the palette", prog, [&]() { nanimconv::detectPalette(gif, s.cands, det, [&](double f, const char* w) { return report(&prog, f, w); }); })) { MessageBoxW(s.h, L"Could not start the worker thread.", L"Palette detector", MB_OK | MB_ICONERROR); return; }
    if (!det.ok) { if (det.error != "Cancelled.") setLog(s, "The GIF could not be read:\n" + det.error); return; }
    setLog(s, det.summary + (det.needsFit ? "\nThis GIF is not 256x240; see \"If the GIF is not 256x240\"." : ""));
}

void doConvert(St& s) {
    auto box = [&](const std::wstring& t, UINT st) { return MessageBoxW(s.h, t.c_str(), L"Convert to .nesanim", st); };
    if (s.gif.empty()) { box(L"Choose the animated GIF first.", MB_OK | MB_ICONINFORMATION); return; }
    saveSettings(s);
    std::wstring dest; if (!askSavePath(s.h, s.gif, L".nesanim", L"NES animation (*.nesanim)\0*.nesanim\0", L"nesanim", L"Save the animation as", dest)) return;
    std::vector<uint8_t> gif; if (!readFile(s.gif, gif)) { box(L"Could not read " + s.gif, MB_OK | MB_ICONERROR); return; }
    nanimconv::Options o; o.candidates = s.cands; int p = sel(s.h, IDC_PAL); o.paletteId = p <= 0 || p > (int)s.cands.size() ? "" : s.cands[p - 1].id;
    int fi = sel(s.h, IDC_FIT), li = sel(s.h, IDC_LOOP); o.fit = FITS[fi < 0 ? 0 : fi]; o.loopCount = LOOPS[li < 0 ? 0 : li]; o.loopMode = std::max(0, sel(s.h, IDC_LMODE));
    o.flac = checked(s.h, IDC_FLAC); o.normalize = checked(s.h, IDC_NORM); o.title = U8(getText(s.h, IDC_TITLE)); o.nsfSong = std::max(0, _wtoi(getText(s.h, IDC_SONG).c_str()));
    if (!s.nsf.empty() && !readFile(s.nsf, o.nsf)) { box(L"Could not read " + s.nsf, MB_OK | MB_ICONERROR); return; }
    if (!s.wav.empty() && !readFile(s.wav, o.wav)) { box(L"Could not read " + s.wav, MB_OK | MB_ICONERROR); return; }
    o.meta = "tool=FlipNES\nsource_gif=" + U8(baseName(s.gif, true)) + (s.nsf.empty() ? "" : "\nsource_nsf=" + U8(baseName(s.nsf, true))) + (s.wav.empty() ? "" : "\nsource_wav=" + U8(baseName(s.wav, true))) + "\n";
    Prog prog; nanimconv::Result res;
    if (!runWithProgress(s.h, L"Converting", prog, [&]() { nanimconv::convert(gif, o, res, [&](double f, const char* w) { return report(&prog, f, w); }); std::vector<uint8_t>().swap(gif); })) { box(L"Could not start the worker thread.", MB_OK | MB_ICONERROR); return; }
    if (!res.ok) { if (res.error == "Cancelled.") { setLog(s, "Cancelled."); return; } setLog(s, "The conversion failed:\n" + res.error); box(W("The conversion failed:\n\n" + res.error), MB_OK | MB_ICONWARNING); return; }
    if (!writeFile(dest, res.file.data(), res.file.size())) { box(L"Could not write " + dest, MB_OK | MB_ICONERROR); return; }
    setLog(s, res.report); setStatus(L"Converted " + baseName(s.gif, true) + L" to " + baseName(dest, true) + L".");
    if (box(L"Saved " + baseName(dest, true) + L" (" + std::to_wstring((res.file.size() + 1023) / 1024) + L" KB).\n\nPlay it in the emulator now?", MB_YESNO | MB_ICONINFORMATION) == IDYES) { s.outPath = dest; s.open = true; s.done = true; }
}

LRESULT CALLBACK animProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    St* s = (St*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (s) {
        if (m == WM_CLOSE) { saveSettings(*s); s->done = true; return 0; }
        if (m == WM_COMMAND) {
            switch (LOWORD(w)) {
            case IDCANCEL: saveSettings(*s); s->done = true; return 0;
            case IDC_GIFB: if (pickOpen(h, L"Animated GIF (*.gif)\0*.gif\0All files\0*.*\0", L"Choose the animated GIF", s->gif)) { setText(h, IDC_GIF, s->gif); if (getText(h, IDC_TITLE).empty()) setText(h, IDC_TITLE, baseName(s->gif, false)); } return 0;
            case IDC_NSFB: if (pickOpen(h, L"NSF tune (*.nsf)\0*.nsf\0All files\0*.*\0", L"Choose the NSF tune", s->nsf)) setText(h, IDC_NSF, s->nsf); return 0;
            case IDC_NSFX: s->nsf.clear(); setText(h, IDC_NSF, L""); return 0;
            case IDC_WAVB: if (pickOpen(h, L"WAV audio (*.wav)\0*.wav\0All files\0*.*\0", L"Choose the .wav audio", s->wav)) setText(h, IDC_WAV, s->wav); return 0;
            case IDC_WAVX: s->wav.clear(); setText(h, IDC_WAV, L""); return 0;
            case IDC_DETECT: doDetect(*s); return 0;
            case IDC_CONVERT: doConvert(*s); return 0;
            }
        }
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

bool convertAnimation(HWND owner, const AnimPrefill& pf, std::wstring& outPath) {
    WNDCLASSW wc = {}; if (!GetClassInfoW(hInst, L"FlipNESAnimConv", &wc)) { wc.lpfnWndProc = animProc; wc.hInstance = hInst; wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"FlipNESAnimConv"; RegisterClassW(&wc); }
    St s; s.gif = pf.gif; s.nsf = pf.nsf; s.wav = pf.wav;
    uint32_t cur[64]; for (int i = 0; i < 64; i++) { uint32_t c = nes::PAL[i]; cur[i] = (c & 255) << 16 | (c >> 8 & 255) << 8 | (c >> 16 & 255); }     // PAL is 0xAABBGGRR
    s.cands = nanimconv::standardCandidates(cur, currentPaletteId().c_str(), cfg.geti("pal_tint", 56), cfg.geti("pal_hue", 72));
    RECT r = {0, 0, 580, 510}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_POPUP; AdjustWindowRect(&r, st, FALSE);
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, L"FlipNESAnimConv", L"Convert a GIF to .nesanim", st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, owner, nullptr, hInst, nullptr);
    if (!h) return false; s.h = h; SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)&s);
    const DWORD RO = WS_BORDER | ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP, CB = CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP;
    makeCtl(h, L"STATIC", L"Animated GIF (256x240, drawn with a NES palette):", 0, 12, 10, 556, 16, 0);
    makeCtl(h, L"EDIT", s.gif.c_str(), RO, 12, 28, 478, 22, IDC_GIF); makeCtl(h, L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, 496, 27, 72, 24, IDC_GIFB);
    makeCtl(h, L"STATIC", L"NSF tune (optional; played by the emulated NES sound chip):", 0, 12, 60, 556, 16, 0);
    makeCtl(h, L"EDIT", s.nsf.c_str(), RO, 12, 78, 410, 22, IDC_NSF); makeCtl(h, L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, 428, 77, 72, 24, IDC_NSFB); makeCtl(h, L"BUTTON", L"Remove", BS_PUSHBUTTON | WS_TABSTOP, 506, 77, 62, 24, IDC_NSFX);
    makeCtl(h, L"STATIC", L"Song number (0 = the tune's own start song):", 0, 12, 108, 260, 16, 0); makeCtl(h, L"EDIT", L"0", WS_BORDER | ES_NUMBER | WS_TABSTOP, 276, 105, 50, 22, IDC_SONG);
    makeCtl(h, L"STATIC", L"PCM audio .wav (optional; mixed in with the NSF):", 0, 12, 138, 556, 16, 0);
    makeCtl(h, L"EDIT", s.wav.c_str(), RO, 12, 156, 410, 22, IDC_WAV); makeCtl(h, L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, 428, 155, 72, 24, IDC_WAVB); makeCtl(h, L"BUTTON", L"Remove", BS_PUSHBUTTON | WS_TABSTOP, 506, 155, 62, 24, IDC_WAVX);
    makeCtl(h, L"BUTTON", L"Store the audio as FLAC (smaller, lossless)", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 184, 270, 20, IDC_FLAC); makeCtl(h, L"BUTTON", L"Normalise the level", BS_AUTOCHECKBOX | WS_TABSTOP, 296, 184, 270, 20, IDC_NORM);
    SendMessageW(GetDlgItem(h, IDC_FLAC), BM_SETCHECK, cfg.geti("anim_flac", 1) ? BST_CHECKED : BST_UNCHECKED, 0); SendMessageW(GetDlgItem(h, IDC_NORM), BM_SETCHECK, cfg.geti("anim_norm", 0) ? BST_CHECKED : BST_UNCHECKED, 0);

    makeCtl(h, L"STATIC", L"Palette:", 0, 12, 218, 170, 16, 0); makeCtl(h, L"COMBOBOX", L"", CB, 190, 214, 378, 240, IDC_PAL);
    addItem(h, IDC_PAL, L"Detect automatically (recommended)"); int ps = 0; std::string want = cfg.gets("anim_pal", "");
    for (size_t i = 0; i < s.cands.size(); i++) { addItem(h, IDC_PAL, W(s.cands[i].name + " [" + s.cands[i].id + "]")); if (!want.empty() && s.cands[i].id == want && !ps) ps = (int)i + 1; }
    SendMessageW(GetDlgItem(h, IDC_PAL), CB_SETCURSEL, ps, 0);
    makeCtl(h, L"STATIC", L"If the GIF is not 256x240:", 0, 12, 250, 170, 16, 0); makeCtl(h, L"COMBOBOX", L"", CB, 190, 246, 378, 120, IDC_FIT);
    for (const wchar_t* t : {L"Scale to fit (black bars)", L"Stretch to fill", L"Centre (crop or pad with black)", L"Refuse (the GIF must be 256x240)"}) addItem(h, IDC_FIT, t);
    SendMessageW(GetDlgItem(h, IDC_FIT), CB_SETCURSEL, std::max(0, std::min(3, cfg.geti("anim_fit", 0))), 0);
    makeCtl(h, L"STATIC", L"The picture loops:", 0, 12, 282, 170, 16, 0); makeCtl(h, L"COMBOBOX", L"", CB, 190, 278, 378, 120, IDC_LOOP);
    for (const wchar_t* t : {L"Forever", L"As the GIF says (a GIF without a loop setting plays once)", L"Once, then holds the last frame"}) addItem(h, IDC_LOOP, t);
    SendMessageW(GetDlgItem(h, IDC_LOOP), CB_SETCURSEL, std::max(0, std::min(2, cfg.geti("anim_loop", 0))), 0);
    makeCtl(h, L"STATIC", L"Audio and looping:", 0, 12, 314, 170, 16, 0); makeCtl(h, L"COMBOBOX", L"", CB, 190, 310, 378, 120, IDC_LMODE);
    for (const wchar_t* t : {L"Audio plays once; the picture loops by itself", L"The .wav loops by itself (the NSF runs on)", L"Everything restarts together when the picture loops"}) addItem(h, IDC_LMODE, t);
    SendMessageW(GetDlgItem(h, IDC_LMODE), CB_SETCURSEL, std::max(0, std::min(2, cfg.geti("anim_lmode", 0))), 0);
    makeCtl(h, L"STATIC", L"Title (optional):", 0, 12, 346, 170, 16, 0); makeCtl(h, L"EDIT", baseName(s.gif, false).c_str(), WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 190, 342, 378, 22, IDC_TITLE);
    makeCtl(h, L"EDIT", L"The palette detector compares the colours of the GIF with every palette FlipNES knows and picks the best match. Pictures drawn with a NES palette convert exactly; any other colour is snapped to the nearest NES colour.",
            WS_BORDER | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 12, 376, 556, 90, IDC_LOG);
    makeCtl(h, L"BUTTON", L"Detect palette", BS_PUSHBUTTON | WS_TABSTOP, 12, 476, 110, 26, IDC_DETECT); makeCtl(h, L"BUTTON", L"Convert...", BS_DEFPUSHBUTTON | WS_TABSTOP, 338, 476, 110, 26, IDC_CONVERT); makeCtl(h, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, 458, 476, 110, 26, IDCANCEL);
    RECT orc; GetWindowRect(owner, &orc); SetWindowPos(h, nullptr, (orc.left + orc.right - (r.right - r.left)) / 2, std::max(0L, (orc.top + orc.bottom - (r.bottom - r.top)) / 2), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(h, SW_SHOW); EnableWindow(owner, FALSE); SetFocus(GetDlgItem(h, s.gif.empty() ? IDC_GIFB : IDC_CONVERT));
    MSG msg; while (!s.done && GetMessageW(&msg, nullptr, 0, 0) > 0) { if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
    EnableWindow(owner, TRUE); DestroyWindow(h); SetForegroundWindow(owner);
    if (s.open) { outPath = s.outPath; return true; }
    return false;
}

}  // namespace tools
