// Windows front end for the Study Box recording tools: the .wav -> .studybox converter (src/wav2studybox.cpp) and the .wav preparation
// (src/tapeprep.cpp): file dialogs, a progress window and the result summaries.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include "app.h"
#include "convutil.h"
#include "audio.h"
#include "../wav2studybox.h"
#include "../tapeprep.h"
#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <functional>

namespace tools {

struct Work { std::function<void()> fn; Prog* prog; };

bool report(Prog* p, double f, const char* w) { InterlockedExchange(&p->pct, (LONG)(f * 100.0)); p->what = w; return p->cancel == 0; }

static DWORD WINAPI worker(LPVOID p) {
    Work* w = (Work*)p; w->fn(); InterlockedExchange(&w->prog->done, 1); return 0;
}

namespace { enum { ID_TEXT = 10, ID_BAR = 11 }; }
static LRESULT CALLBACK progressProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Prog* j = (Prog*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (j && ((m == WM_COMMAND && LOWORD(w) == IDCANCEL) || m == WM_CLOSE)) { InterlockedExchange(&j->cancel, 1); SetWindowTextW(GetDlgItem(h, ID_TEXT), L"Cancelling..."); return 0; }
    return DefWindowProcW(h, m, w, l);
}

// Runs fn on a worker thread while a small progress window (with Cancel) is shown and the main window is disabled. False if no thread could be started.
bool runWithProgress(HWND owner, const wchar_t* title, Prog& prog, const std::function<void()>& fn) {
    WNDCLASSW wc = {}; if (!GetClassInfoW(hInst, L"FlipNESConvert", &wc)) { wc.lpfnWndProc = progressProc; wc.hInstance = hInst; wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"FlipNESConvert"; RegisterClassW(&wc); }
    RECT r = {0, 0, 380, 108}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_POPUP; AdjustWindowRect(&r, st, FALSE);
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, L"FlipNESConvert", title, st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, owner, nullptr, hInst, nullptr);
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)&prog);
    makeCtl(h, L"STATIC", L"Starting...", 0, 12, 12, 356, 18, ID_TEXT); HWND bar = makeCtl(h, PROGRESS_CLASSW, L"", 0, 12, 36, 356, 18, ID_BAR);
    SendMessageW(bar, PBM_SETRANGE32, 0, 100); makeCtl(h, L"BUTTON", L"Cancel", BS_DEFPUSHBUTTON | WS_TABSTOP, 293, 68, 75, 24, IDCANCEL);
    RECT orc; GetWindowRect(owner, &orc); SetWindowPos(h, nullptr, (orc.left + orc.right - (r.right - r.left)) / 2, (orc.top + orc.bottom - (r.bottom - r.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(h, SW_SHOW); EnableWindow(owner, FALSE); audio::setMuted(true);

    Work work; work.fn = fn; work.prog = &prog; HANDLE th = CreateThread(nullptr, 0, worker, &work, 0, nullptr);
    if (!th) { EnableWindow(owner, TRUE); DestroyWindow(h); audio::setMuted(false); return false; }
    while (!prog.done) {
        MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
        if (!prog.cancel) { SendMessageW(bar, PBM_SETPOS, (WPARAM)prog.pct, 0); SetWindowTextW(GetDlgItem(h, ID_TEXT), W(prog.what).c_str()); }
        MsgWaitForMultipleObjects(1, &th, FALSE, 80, QS_ALLINPUT);
    }
    WaitForSingleObject(th, INFINITE); CloseHandle(th);
    EnableWindow(owner, TRUE); SetForegroundWindow(owner); DestroyWindow(h); audio::clear(); audio::setMuted(false);
    return true;
}

bool askSavePath(HWND owner, const std::wstring& srcPath, const wchar_t* suffix, const wchar_t* filter, const wchar_t* ext, const wchar_t* title, std::wstring& out) {
    wchar_t path[MAX_PATH] = L""; std::wstring name = baseName(srcPath, false) + suffix; wcsncpy(path, name.c_str(), MAX_PATH - 1);
    std::wstring dir = dirName(srcPath); OPENFILENAMEW of = {sizeof of}; of.hwndOwner = owner; of.lpstrFilter = filter; of.lpstrFile = path; of.nMaxFile = MAX_PATH;
    of.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str(); of.lpstrTitle = title; of.lpstrDefExt = ext; of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&of)) return false; out = path; return true;
}

namespace {

// numbers inside names compare as numbers: page2 before page10
bool naturalLess(const std::wstring& a, const std::wstring& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (iswdigit(a[i]) && iswdigit(b[j])) {
            size_t i2 = i, j2 = j; while (i2 < a.size() && iswdigit(a[i2])) i2++; while (j2 < b.size() && iswdigit(b[j2])) j2++;
            std::wstring x = a.substr(i, i2 - i), y = b.substr(j, j2 - j); x.erase(0, std::min(x.find_first_not_of(L'0'), x.size())); y.erase(0, std::min(y.find_first_not_of(L'0'), y.size()));
            if (x.size() != y.size()) return x.size() < y.size(); if (x != y) return x < y; i = i2; j = j2;
        } else { wchar_t c = towlower(a[i]), d = towlower(b[j]); if (c != d) return c < d; i++; j++; }
    }
    return a.size() - i < b.size() - j;
}

// choose several files; each becomes one page of the tape, in name order
bool pickPageFiles(HWND owner, std::vector<std::vector<uint8_t>>& pages) {
    std::vector<wchar_t> buf(65536, 0); OPENFILENAMEW of = {sizeof of}; of.hwndOwner = owner; of.lpstrFilter = L"Page files (*.*)\0*.*\0"; of.lpstrFile = buf.data(); of.nMaxFile = (DWORD)buf.size();
    of.lpstrTitle = L"Choose the page files (one file per page, taken in name order)"; of.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&of)) return false;
    std::vector<std::wstring> parts; for (const wchar_t* p = buf.data(); *p; p += wcslen(p) + 1) parts.push_back(p);
    std::vector<std::wstring> files; if (parts.size() == 1) files.push_back(parts[0]); else for (size_t i = 1; i < parts.size(); i++) files.push_back(parts[0] + L"\\" + parts[i]);
    std::sort(files.begin(), files.end(), naturalLess); pages.clear();
    for (const std::wstring& f : files) { std::vector<uint8_t> d; if (!readFile(f, d) || d.empty()) { MessageBoxW(owner, (L"Could not read " + f + L" (or it is empty).").c_str(), L"Prepare a .wav", MB_OK | MB_ICONERROR); return false; } pages.push_back(d); }
    return !pages.empty();
}

std::wstring lastLines(const std::string& s, size_t n) {            // the end of a report: the part with the verdict
    std::vector<std::string> lines; size_t a = 0; while (a < s.size()) { size_t b = s.find('\n', a); if (b == std::string::npos) b = s.size(); if (b > a) lines.push_back(s.substr(a, b - a)); a = b + 1; }
    std::string o; for (size_t i = lines.size() > n ? lines.size() - n : 0; i < lines.size(); i++) o += lines[i] + "\n"; return W(o);
}

}  // namespace

// Converts a Study Box cassette recording. Returns true when the .studybox was written AND the user wants it opened now (outPath is set then).
bool convertWavFile(HWND owner, const std::wstring& wavPath, std::wstring& outPath) {
    auto box = [&](const std::wstring& t, UINT style) { return MessageBoxW(owner, t.c_str(), L"Convert Study Box recording", style); };
    std::wstring dest; if (!askSavePath(owner, wavPath, L".studybox", L"Study Box tape (*.studybox)\0*.studybox\0", L"studybox", L"Save the converted tape as", dest)) return false;
    std::vector<uint8_t> wav; if (!readFile(wavPath, wav)) { box(L"Could not read " + wavPath, MB_OK | MB_ICONERROR); return false; }
    w2s::Options opt; opt.dataChannel = cfg.geti("w2s_channel", -1); opt.flac = cfg.geti("w2s_flac", 1) != 0; opt.leadinBits = std::max(50, cfg.geti("w2s_split", 1500));
    Prog prog; w2s::Result res;
    if (!runWithProgress(owner, L"Converting recording", prog, [&]() { w2s::convert(wav, opt, res, [&](double f, const char* w) { return report(&prog, f, w); }); std::vector<uint8_t>().swap(wav); })) { box(L"Could not start the conversion thread.", MB_OK | MB_ICONERROR); return false; }

    if (!res.ok) {
        if (res.error == "Cancelled.") { setStatus(L"Conversion cancelled."); return false; }
        std::wstring m = L"The recording could not be converted:\n\n" + W(res.error) + L"\n\n" + W(res.report);
        if (res.error.compare(0, 14, "No pages found") == 0) m += L"\nIf this is not a tape recording yet (wrong channels, a low sample rate, or just a sound), try \"Prepare a .wav for the converter\" in the same menu.";
        box(m, MB_OK | MB_ICONWARNING); return false;
    }
    if (!writeFile(dest, res.studybox.data(), res.studybox.size())) { box(L"Could not write " + dest, MB_OK | MB_ICONERROR); return false; }
    std::wstring msg = std::to_wstring(res.pages) + L" page(s), " + std::to_wstring(res.dataBytes) + L" bytes of lesson data.\nSaved " + baseName(dest, true) + L" (" + std::to_wstring((res.studybox.size() + 524288) / 1048576) + L" MB).";
    if (res.badPages) {
        std::wstring rep = dest + L".report.txt"; writeFile(rep, res.report.data(), res.report.size());
        msg += L"\n\n" + std::to_wstring(res.badPages) + L" page(s) had read errors or were cut short (see the clock errors / CUT notes in the report saved next to the tape: " + baseName(rep, true) + L"). The tape will still play, but those pages may be damaged.";
    }
    msg += L"\n\nOpen it in the emulator now?";
    setStatus(L"Converted " + baseName(wavPath, true) + L" to " + baseName(dest, true) + L".");
    if (box(msg, MB_YESNO | (res.badPages ? MB_ICONWARNING : MB_ICONINFORMATION)) == IDYES) { outPath = dest; return true; }
    return false;
}

// Gets a .wav ready for the converter (fix a recording, or build a tape around a sound). Returns true when the prepared .wav was written AND the user
// wants it converted to a .studybox now (outPath is then the prepared .wav).
bool prepareWavFile(HWND owner, const std::wstring& wavPath, std::wstring& outPath) {
    auto box = [&](const std::wstring& t, UINT style) { return MessageBoxW(owner, t.c_str(), L"Prepare a .wav for the converter", style); };
    tp::Options opt; opt.mode = cfg.geti("tp_mode", 0); opt.dataChannel = cfg.geti("tp_channel", -1); opt.level = cfg.geti("tp_level", 1) != 0; opt.narrationEach = cfg.geti("tp_each", 1) != 0;
    opt.gap = std::max(0.0, cfg.getd("tp_gap", 0.25)); opt.selfTestPages = std::max(1, std::min(12, cfg.geti("tp_pages", 6)));
    if (opt.mode != 1 && cfg.geti("tp_own", 0) && !pickPageFiles(owner, opt.pageFiles)) return false;                // asked up front: it only matters if a tape gets built
    std::wstring dest; if (!askSavePath(owner, wavPath, L"_tape.wav", L"WAV file (*.wav)\0*.wav\0", L"wav", L"Save the prepared .wav as", dest)) return false;
    std::vector<uint8_t> wav; if (!readFile(wavPath, wav)) { box(L"Could not read " + wavPath, MB_OK | MB_ICONERROR); return false; }
    Prog prog; tp::Result res;
    if (!runWithProgress(owner, L"Preparing the .wav", prog, [&]() { tp::prepare(wav, opt, res, [&](double f, const char* w) { return report(&prog, f, w); }); std::vector<uint8_t>().swap(wav); })) { box(L"Could not start the worker thread.", MB_OK | MB_ICONERROR); return false; }

    if (!res.ok) { if (res.error == "Cancelled.") setStatus(L"Cancelled."); else box(L"The .wav could not be prepared:\n\n" + W(res.error), MB_OK | MB_ICONWARNING); return false; }
    if (res.leadIns == 0) { box(L"Nothing was saved: the result would have no Study Box signal on the right channel, so the converter would find no pages.\n\n" + lastLines(res.report, 6) +
        L"\nIf this is only a sound, set Prepare settings > Mode to \"Always build a tape from a sound\"; if it is a recording, try another data channel.", MB_OK | MB_ICONWARNING); return false; }
    if (!writeFile(dest, res.wav.data(), res.wav.size())) { box(L"Could not write " + dest, MB_OK | MB_ICONERROR); return false; }
    setStatus(L"Prepared " + baseName(wavPath, true) + L" as " + baseName(dest, true) + L".");
    std::wstring msg = std::wstring(res.modeUsed == 1 ? L"Fixed the recording" : L"Built a tape from the sound") + L" and saved " + baseName(dest, true) + L".\n\n" + lastLines(res.report, 6) +
        (res.modeUsed == 2 && opt.pageFiles.empty() ? L"\nThe pages are the self-test pages for the synthetic test BIOS, not lesson data.\n" : L"") + L"\nConvert it to a .studybox now?";
    if (box(msg, MB_YESNO | MB_ICONINFORMATION) == IDYES) { outPath = dest; return true; }
    return false;
}

}  // namespace tools
