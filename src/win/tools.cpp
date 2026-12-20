// Tool windows: memory viewer, PPU viewer, cheat manager, video settings, number prompt.
#include "app.h"
#include "video.h"
#include "../asm6502.h"
#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <functional>
#include <map>

namespace tools {
static HFONT guiFont() { static HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT); return f; }
HWND makeCtl(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, parent, (HMENU)(INT_PTR)id, hInst, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)guiFont(), TRUE); return c;
}
static void regClass(const wchar_t* name, WNDPROC proc, HBRUSH bg = (HBRUSH)(COLOR_BTNFACE + 1)) {
    WNDCLASSW wc = {}; if (GetClassInfoW(hInst, name, &wc)) return;
    wc.lpfnWndProc = proc; wc.hInstance = hInst; wc.hbrBackground = bg; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = name; RegisterClassW(&wc);
}
static std::wstring fmt(const wchar_t* f, ...) { wchar_t b[512]; va_list a; va_start(a, f); _vsnwprintf(b, 512, f, a); va_end(a); return b; }

// ---- number prompt (modal) -----------------------------------------------------------------------------------
namespace {
struct PromptState { HWND edit; double* v; bool done, ok; };
LRESULT CALLBACK promptProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    PromptState* s = (PromptState*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_COMMAND && s) {
        if (LOWORD(w) == IDOK) { wchar_t b[64]; GetWindowTextW(s->edit, b, 64); *s->v = wcstod(b, nullptr); s->ok = true; s->done = true; return 0; }
        if (LOWORD(w) == IDCANCEL) { s->done = true; return 0; }
    }
    if (m == WM_CLOSE && s) { s->done = true; return 0; }
    return DefWindowProcW(h, m, w, l);
}
}
bool promptNumber(HWND owner, const wchar_t* title, const wchar_t* label, double& v) {
    regClass(L"FlipNESPrompt", promptProc);
    RECT r = {0, 0, 300, 100}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_POPUP; AdjustWindowRect(&r, st, FALSE);
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, L"FlipNESPrompt", title, st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, owner, nullptr, hInst, nullptr);
    PromptState s = {}; s.v = &v; SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)&s);
    makeCtl(h, L"STATIC", label, 0, 12, 12, 276, 18, 0); wchar_t b[64]; _snwprintf(b, 64, L"%g", v);
    s.edit = makeCtl(h, L"EDIT", b, WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 12, 36, 276, 22, 100);
    makeCtl(h, L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 130, 68, 75, 24, IDOK); makeCtl(h, L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 213, 68, 75, 24, IDCANCEL);
    ShowWindow(h, SW_SHOW); EnableWindow(owner, FALSE); SetFocus(s.edit); SendMessageW(s.edit, EM_SETSEL, 0, -1);
    MSG msg; while (!s.done && GetMessageW(&msg, nullptr, 0, 0) > 0) { if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
    EnableWindow(owner, TRUE); DestroyWindow(h); SetForegroundWindow(owner); return s.ok;
}

// ---- shared: write the ROM with the current PRG/CHR edits (used by the memory viewer and the tile editor) -------------
// returns 1 saved, 0 cancelled, -1 could not write, -2 nothing to save
static int saveRomDialog(HWND h) {
    std::vector<uint8_t> rom = nes::buildRomWithEdits(); if (rom.empty()) { MessageBoxW(h, L"This game has no .nes image to save (FDS disks cannot be saved from here).", L"Save ROM", MB_ICONINFORMATION); return -2; }
    wchar_t path[MAX_PATH] = L""; std::wstring base = baseName(currentRomPath(), false) + L"_edited.nes"; wcsncpy(path, base.c_str(), MAX_PATH - 1);
    OPENFILENAMEW of = {sizeof of}; of.hwndOwner = h; of.lpstrFilter = L"NES ROM (*.nes)\0*.nes\0"; of.lpstrFile = path; of.nMaxFile = MAX_PATH; of.Flags = OFN_OVERWRITEPROMPT; of.lpstrDefExt = L"nes";
    if (!GetSaveFileNameW(&of)) return 0; return writeFile(path, rom.data(), rom.size()) ? 1 : -1;
}

// ---- memory viewer ------------------------------------------------------------------------------------------
namespace {
struct MemRegion { std::wstring name; int size; std::function<int(int)> rd; std::function<void(int, int)> wr; };
HWND hHex = nullptr, hHexMem, hHexGo, hHexFind; std::vector<MemRegion> regions; int hxSel = 0, hxTop = 0, hxCur = 0, hxNib = -1, hxRows = 20; std::vector<int> hxPrev, hxFlash; HFONT hxFont = nullptr; int cw = 8, chh = 16;
enum { ID_HMEM = 10, ID_HGO, ID_HFIND, ID_HGOBTN, ID_HFINDBTN, ID_HSAVE, ID_HTIMER = 1, TOP = 52 };
void buildRegions() {
    regions.clear(); using nes::cpuPeek; using nes::cpuPoke;
    regions.push_back({L"CPU memory ($0000-$FFFF)", 0x10000, [](int a) { return nes::cpuPeek(a); }, [](int a, int v) { nes::cpuPoke(a, v); }});
    regions.push_back({L"Internal RAM (2 KB)", 2048, [](int a) { return (int)nes::ram[a]; }, [](int a, int v) { nes::ram[a] = (uint8_t)v; }});
    regions.push_back({L"Save / work RAM", (int)nes::sram.size(), [](int a) { return a < (int)nes::sram.size() ? (int)nes::sram[a] : 0; }, [](int a, int v) { if (a < (int)nes::sram.size()) nes::sram[a] = (uint8_t)v; }});
    regions.push_back({L"PRG ROM / BIOS", (int)nes::prg.size(), [](int a) { return a < (int)nes::prg.size() ? (int)nes::prg[a] : 0; }, [](int a, int v) { if (a < (int)nes::prg.size()) nes::prg[a] = (uint8_t)v; }});
    regions.push_back({nes::chrRam ? L"CHR RAM" : L"CHR ROM", (int)nes::chr.size(), [](int a) { return a < (int)nes::chr.size() ? (int)nes::chr[a] : 0; }, [](int a, int v) { if (a < (int)nes::chr.size()) nes::chr[a] = (uint8_t)v; }});
    regions.push_back({L"PPU memory ($0000-$3FFF)", 0x4000, [](int a) { return nes::ppuPeek(a); }, [](int a, int v) { nes::ppuPoke(a, v); }});
    regions.push_back({L"Nametable RAM (2 KB)", 2048, [](int a) { return (int)nes::vram[a]; }, [](int a, int v) { nes::vram[a] = (uint8_t)v; }});
    regions.push_back({L"Palette RAM (32 bytes)", 32, [](int a) { return (int)nes::pram[a]; }, [](int a, int v) { nes::pram[a] = (uint8_t)v; }});
    regions.push_back({L"Sprite RAM / OAM (256 bytes)", 256, [](int a) { return (int)nes::oam[a]; }, [](int a, int v) { nes::oam[a] = (uint8_t)v; }});
}
MemRegion& cur() { return regions[std::min<size_t>(hxSel, regions.size() - 1)]; }
void hexClamp() { int n = cur().size; if (hxCur >= n) hxCur = n - 1; if (hxCur < 0) hxCur = 0; int rows = (n + 15) / 16, mx = std::max(0, rows - hxRows); int row = hxCur / 16; if (row < hxTop) hxTop = row; if (row >= hxTop + hxRows) hxTop = row - hxRows + 1; hxTop = std::max(0, std::min(hxTop, mx));
    SCROLLINFO si = {sizeof si, SIF_RANGE | SIF_PAGE | SIF_POS, 0, std::max(0, rows - 1), (UINT)hxRows, hxTop, 0}; SetScrollInfo(hHex, SB_VERT, &si, TRUE); }
void hexPaint(HDC dc, RECT rc) {
    HDC m = CreateCompatibleDC(dc); HBITMAP bm = CreateCompatibleBitmap(dc, rc.right, rc.bottom); HGDIOBJ ob = SelectObject(m, bm); HGDIOBJ of = SelectObject(m, hxFont);
    FillRect(m, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH)); SetBkMode(m, TRANSPARENT);
    MemRegion& R = cur(); int n = R.size; int rows = (n + 15) / 16; hxRows = std::max(1, (int)((rc.bottom - TOP) / chh));
    if (hxPrev.size() != (size_t)hxRows * 16 || false) { hxPrev.assign((size_t)hxRows * 16, -1); hxFlash.assign((size_t)hxRows * 16, 0); }
    SetTextColor(m, RGB(110, 110, 110));
    std::wstring head = L"Offset   "; for (int i = 0; i < 16; i++) head += fmt(L"%02X ", i) + (i == 7 ? L" " : L""); TextOutW(m, 8, TOP - chh, head.c_str(), (int)head.size());
    for (int r = 0; r < hxRows; r++) {
        int row = hxTop + r; if (row >= rows) break; int y = TOP + r * chh, base = row * 16;
        SetTextColor(m, RGB(100, 100, 100)); std::wstring a = fmt(R.size > 0x10000 ? L"%06X" : L"%04X", base); TextOutW(m, 8, y, a.c_str(), (int)a.size());
        for (int i = 0; i < 16; i++) {
            int addr = base + i; if (addr >= n) break; int v = R.rd(addr); int x = 8 + (9 + i * 3 + (i >= 8 ? 1 : 0)) * cw; int pi = r * 16 + i;
            if (hxPrev[pi] >= 0 && hxPrev[pi] != v) hxFlash[pi] = 12; else if (hxFlash[pi] > 0) hxFlash[pi]--; hxPrev[pi] = v;
            if (addr == hxCur) { RECT sr = {x - 2, y, x + 2 * cw + 2, y + chh}; HBRUSH b = CreateSolidBrush(RGB(51, 153, 255)); FillRect(m, &sr, b); DeleteObject(b); SetTextColor(m, RGB(255, 255, 255)); }
            else SetTextColor(m, hxFlash[pi] > 0 ? RGB(220, 20, 20) : v == 0 ? RGB(150, 150, 150) : RGB(0, 0, 0));
            std::wstring t = fmt(L"%02X", v); if (addr == hxCur && hxNib >= 0) t = fmt(L"%X_", hxNib); TextOutW(m, x, y, t.c_str(), 2);
            int ax = 8 + (9 + 49 + 2 + i) * cw; wchar_t ch = (v >= 32 && v < 127) ? (wchar_t)v : L'.'; SetTextColor(m, addr == hxCur ? RGB(30, 90, 200) : RGB(60, 60, 60)); TextOutW(m, ax, y, &ch, 1);
        }
    }
    BitBlt(dc, 0, 0, rc.right, rc.bottom, m, 0, 0, SRCCOPY); SelectObject(m, of); SelectObject(m, ob); DeleteObject(bm); DeleteDC(m);
}
int parseHex(const wchar_t* s) { return (int)wcstol(s, nullptr, 16); }
LRESULT CALLBACK hexProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE: SetTimer(h, ID_HTIMER, 60, nullptr); return 0;
        case WM_TIMER: { RECT rc; GetClientRect(h, &rc); rc.top = TOP - chh; InvalidateRect(h, &rc, FALSE); return 0; }
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc); hexClamp(); hexPaint(dc, rc); EndPaint(h, &ps); return 0; }
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: hexClamp(); return 0;
        case WM_VSCROLL: { SCROLLINFO si = {sizeof si, SIF_ALL}; GetScrollInfo(h, SB_VERT, &si); int p = si.nPos; switch (LOWORD(w)) { case SB_LINEUP: p--; break; case SB_LINEDOWN: p++; break; case SB_PAGEUP: p -= hxRows; break; case SB_PAGEDOWN: p += hxRows; break; case SB_THUMBTRACK: case SB_THUMBPOSITION: p = si.nTrackPos; break; } hxTop = std::max(0, p); hexClamp(); InvalidateRect(h, nullptr, FALSE); return 0; }
        case WM_MOUSEWHEEL: hxTop -= GET_WHEEL_DELTA_WPARAM(w) / 120 * 3; hxTop = std::max(0, hxTop); hexClamp(); return 0;
        case WM_LBUTTONDOWN: {
            SetFocus(h); int x = (short)LOWORD(l), y = (short)HIWORD(l); if (y < TOP) return 0; int row = hxTop + (y - TOP) / chh, col = -1;
            for (int i = 0; i < 16; i++) { int cx = 8 + (9 + i * 3 + (i >= 8 ? 1 : 0)) * cw; if (x >= cx - cw / 2 && x < cx + 2 * cw + cw / 2) col = i; }
            if (col < 0) { int ax = 8 + (9 + 49 + 2) * cw; if (x >= ax && x < ax + 16 * cw) col = (x - ax) / cw; }
            if (col >= 0 && row * 16 + col < cur().size) { hxCur = row * 16 + col; hxNib = -1; hexClamp(); InvalidateRect(h, nullptr, FALSE); } return 0; }
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        case WM_KEYDOWN: {
            int d = 0; switch (w) { case VK_LEFT: d = -1; break; case VK_RIGHT: d = 1; break; case VK_UP: d = -16; break; case VK_DOWN: d = 16; break; case VK_PRIOR: d = -16 * hxRows; break; case VK_NEXT: d = 16 * hxRows; break; case VK_HOME: hxCur = 0; hxNib = -1; hexClamp(); return 0; case VK_END: hxCur = cur().size - 1; hxNib = -1; hexClamp(); return 0; case VK_ESCAPE: hxNib = -1; return 0; }
            if (d) { hxCur += d; hxNib = -1; hexClamp(); } return 0; }
        case WM_CHAR: {
            int dgt = -1; wchar_t c = (wchar_t)w; if (c >= '0' && c <= '9') dgt = c - '0'; else if (c >= 'a' && c <= 'f') dgt = c - 'a' + 10; else if (c >= 'A' && c <= 'F') dgt = c - 'A' + 10; if (dgt < 0) return 0;
            MemRegion& R = cur(); if (hxNib < 0) hxNib = dgt; else { R.wr(hxCur, hxNib << 4 | dgt); hxNib = -1; hxCur++; hexClamp(); } return 0; }
        case WM_COMMAND: {
            int id = LOWORD(w);
            if (id == ID_HMEM && HIWORD(w) == CBN_SELCHANGE) { hxSel = (int)SendMessageW(hHexMem, CB_GETCURSEL, 0, 0); hxCur = 0; hxTop = 0; hxNib = -1; hxPrev.clear(); hexClamp(); SetFocus(h); return 0; }
            if (id == ID_HGOBTN) { wchar_t b[32]; GetWindowTextW(hHexGo, b, 32); hxCur = parseHex(b); hxNib = -1; hexClamp(); SetFocus(h); return 0; }
            if (id == ID_HFINDBTN) {
                wchar_t b[128]; GetWindowTextW(hHexFind, b, 128); std::vector<int> pat; for (wchar_t* p = b; *p;) { while (*p == ' ') p++; if (!*p) break; wchar_t* e; long v = wcstol(p, &e, 16); if (e == p) break; pat.push_back((int)v & 255); p = e; }
                if (pat.empty()) return 0; MemRegion& R = cur(); int n = R.size;
                for (int k = 1; k <= n; k++) { int s = (hxCur + k) % n; bool ok = true; for (size_t i = 0; i < pat.size() && ok; i++) if (s + (int)i >= n || R.rd(s + (int)i) != pat[i]) ok = false; if (ok) { hxCur = s; hxNib = -1; hexClamp(); SetWindowTextW(h, L"Memory viewer - found"); SetFocus(h); return 0; } }
                SetWindowTextW(h, L"Memory viewer - not found"); return 0;
            }
            if (id == ID_HSAVE) { int r = saveRomDialog(h); if (r == 1) SetWindowTextW(h, L"Memory viewer - ROM saved"); else if (r == -1) SetWindowTextW(h, L"Memory viewer - could not write the file"); return 0; }
            break;
        }
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: KillTimer(h, ID_HTIMER); hHex = nullptr; if (hxFont) { DeleteObject(hxFont); hxFont = nullptr; } return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}
void showHex(HWND owner) {
    if (hHex) { SetForegroundWindow(hHex); return; }
    regClass(L"FlipNESHex", hexProc, (HBRUSH)GetStockObject(WHITE_BRUSH)); buildRegions();
    hxFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HDC dc = GetDC(nullptr); HGDIOBJ o = SelectObject(dc, hxFont); SIZE sz; GetTextExtentPoint32W(dc, L"0", 1, &sz); cw = sz.cx; chh = sz.cy + 1; SelectObject(dc, o); ReleaseDC(nullptr, dc);
    int width = 8 + (9 + 49 + 2 + 16) * cw + 40; RECT r = {0, 0, width, 580}; DWORD st = (WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX) | WS_VSCROLL; AdjustWindowRect(&r, st, FALSE);
    hHex = CreateWindowExW(0, L"FlipNESHex", L"Memory viewer", st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, hInst, nullptr);
    hHexMem = makeCtl(hHex, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 6, 4, 220, 300, ID_HMEM); for (auto& R : regions) SendMessageW(hHexMem, CB_ADDSTRING, 0, (LPARAM)R.name.c_str()); hxSel = 0; SendMessageW(hHexMem, CB_SETCURSEL, 0, 0);
    makeCtl(hHex, L"STATIC", L"Go to:", 0, 234, 8, 38, 16, 0); hHexGo = makeCtl(hHex, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 274, 4, 50, 22, ID_HGO); makeCtl(hHex, L"BUTTON", L"Go", BS_PUSHBUTTON, 328, 4, 30, 22, ID_HGOBTN);
    makeCtl(hHex, L"STATIC", L"Find:", 0, 366, 8, 32, 16, 0); hHexFind = makeCtl(hHex, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 400, 4, 110, 22, ID_HFIND); makeCtl(hHex, L"BUTTON", L"Find next", BS_PUSHBUTTON, 514, 4, 62, 22, ID_HFINDBTN);
    makeCtl(hHex, L"BUTTON", L"Save ROM...", BS_PUSHBUTTON, 580, 4, 80, 22, ID_HSAVE); makeCtl(hHex, L"STATIC", L"Click a byte and type hex digits to edit it (red = changed recently).", 0, 8, 30, 600, 16, 0); hxCur = 0; hxTop = 0; hxNib = -1; hxPrev.clear(); ShowWindow(hHex, SW_SHOW); (void)owner;
}

// ---- PPU viewer ----------------------------------------------------------------------------------------------
namespace {
HWND hPpu = nullptr; std::vector<uint32_t> ppuPix; const int PW = 800, PH = 580; int ppuPalSel = 0; int ppuTick = 0;
inline uint32_t bgra(int idx) { uint32_t c = nes::PAL[idx & 63]; return (c & 0xFF00FF00u) | (c & 255) << 16 | (c >> 16 & 255); }
void ppuRender() {
    ppuPix.assign((size_t)PW * PH, 0xFF202020u); auto put = [&](int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < PW && y < PH) ppuPix[(size_t)y * PW + x] = c; };
    nes::CpuRegs rg = nes::cpuRegs(); int bgBase = (rg.ctrl & 0x10) ? 0x1000 : 0;
    for (int nt = 0; nt < 4; nt++) for (int ty = 0; ty < 30; ty++) for (int tx = 0; tx < 32; tx++) {
        int base = 0x2000 + nt * 0x400, tile = nes::ppuPeek(base + ty * 32 + tx), at = nes::ppuPeek(base + 0x3c0 + (ty >> 2) * 8 + (tx >> 2)); int pal = at >> (((ty >> 1) & 1) * 4 + ((tx >> 1) & 1) * 2) & 3;
        int ox = (nt & 1) * 256 + tx * 8, oy = (nt >> 1) * 240 + ty * 8;
        for (int y = 0; y < 8; y++) { int lo = nes::ppuPeek(bgBase + tile * 16 + y), hi = nes::ppuPeek(bgBase + tile * 16 + y + 8); for (int x = 0; x < 8; x++) { int c = (lo >> (7 - x) & 1) | (hi >> (7 - x) & 1) << 1; put(8 + ox + x, 8 + oy + y, bgra(nes::pram[c ? pal * 4 + c : 0])); } }
    }
    // scroll window (from t/v) drawn as a wrapping rectangle
    { int sx = ((rg.t & 31) << 3) | 0, sy = (((rg.t >> 5) & 31) << 3) | (rg.t >> 12 & 7); sx += (rg.t >> 10 & 1) * 256; sy += (rg.t >> 11 & 1) * 240; auto dot = [&](int x, int y) { put(8 + ((x % 512) + 512) % 512, 8 + ((y % 480) + 480) % 480, 0xFFFFFFFFu); };
      for (int i = 0; i < 256; i++) { dot(sx + i, sy); dot(sx + i, sy + 239); } for (int i = 0; i < 240; i++) { dot(sx, sy + i); dot(sx + 255, sy + i); } }
    for (int t = 0; t < 2; t++) for (int ty = 0; ty < 16; ty++) for (int tx = 0; tx < 16; tx++) {
        int tile = ty * 16 + tx, ox = 536 + tx * 16, oy = 8 + t * 272 + ty * 16;
        for (int y = 0; y < 8; y++) { int lo = nes::ppuPeek(t * 0x1000 + tile * 16 + y), hi = nes::ppuPeek(t * 0x1000 + tile * 16 + y + 8); for (int x = 0; x < 8; x++) { int c = (lo >> (7 - x) & 1) | (hi >> (7 - x) & 1) << 1; uint32_t col = bgra(nes::pram[c ? ppuPalSel * 4 + c : 0]); for (int q = 0; q < 4; q++) put(ox + x * 2 + (q & 1), oy + y * 2 + (q >> 1), col); } }
    }
    for (int p = 0; p < 8; p++) for (int c = 0; c < 4; c++) for (int y = 0; y < 14; y++) for (int x = 0; x < 7; x++) put(536 + p * 32 + c * 7 + x, 548 + y, bgra(nes::pram[p * 4 + c]));
    for (int y = 0; y < 3; y++) for (int x = 0; x < 28; x++) put(536 + ppuPalSel * 32 + x, 564 + y, 0xFFFFFFFFu);
}
LRESULT CALLBACK ppuProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE: SetTimer(h, 1, 100, nullptr); return 0;
        case WM_TIMER: ppuRender(); InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_LBUTTONDOWN: { int x = (short)LOWORD(l), y = (short)HIWORD(l); if (y >= 546 && y < 570 && x >= 536 && x < 536 + 8 * 32) ppuPalSel = (x - 536) / 32; return 0; }
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); if (ppuPix.empty()) ppuRender(); BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = PW; bi.bmiHeader.biHeight = -PH; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; SetDIBitsToDevice(dc, 0, 0, PW, PH, 0, 0, 0, PH, ppuPix.data(), &bi, DIB_RGB_COLORS); EndPaint(h, &ps); return 0; }
        case WM_ERASEBKGND: return 1;
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: KillTimer(h, 1); hPpu = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}
void showPpu(HWND) {
    if (hPpu) { SetForegroundWindow(hPpu); return; } regClass(L"FlipNESPpu", ppuProc, (HBRUSH)GetStockObject(BLACK_BRUSH));
    RECT r = {0, 0, PW, PH}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX; AdjustWindowRect(&r, st, FALSE);
    hPpu = CreateWindowExW(0, L"FlipNESPpu", L"PPU viewer - nametables, pattern tables, palettes (click a palette to recolour the pattern tables)", st | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, hInst, nullptr);
}

// ---- tile editor ----------------------------------------------------------------------------------------------
// Edits the 2-bit-per-pixel NES tiles stored in CHR (or, for CHR-RAM games, in PRG), with copy / cut / paste, flips, rotate and undo.
namespace {
HWND hTile = nullptr, hTSrc = nullptr, hTPage = nullptr;
enum { ID_TSRC = 1, ID_TPAGE, ID_TCOPY, ID_TCUT, ID_TPASTE, ID_TCLEAR, ID_TFLIPH, ID_TFLIPV, ID_TROT, ID_TUNDO, ID_TSAVE, ID_TGRAY };
const int TW = 730, TH = 556, T_GX = 8, T_GY = 40, T_STRIDE = 25, T_GW = 16 * T_STRIDE + 1, T_EX = 426, T_EY = 40, T_CELL = 36;
std::vector<uint32_t> tPix;
int tSrc = 0, tPage = 0, tSelX = 0, tSelY = 0, tSelW = 1, tSelH = 1, tAncX = 0, tAncY = 0, tPalSel = 0, tPen = 3, tDrag = 0; bool tGray = false;
std::wstring tMsg;
struct TileClip { int w = 0, h = 0; std::vector<uint8_t> d; } tClip;                 // internal copy, used when the system clipboard holds no tiles
struct TUndo { int src; std::vector<std::pair<int, std::vector<uint8_t>>> parts; };
std::vector<TUndo> tUndo;

std::vector<uint8_t>& tbuf() { return tSrc == 0 ? nes::chr : nes::prg; }
int tPages() { return std::max(1, ((int)tbuf().size() + 4095) / 4096); }
int tileOff(int tx, int ty) { return (tPage * 256 + ty * 16 + tx) * 16; }
bool tileOk(int tx, int ty) { return tx >= 0 && ty >= 0 && tx < 16 && ty < 16 && tileOff(tx, ty) + 16 <= (int)tbuf().size(); }
int tpx(int off, int x, int y) { auto& b = tbuf(); return (b[off + y] >> (7 - x) & 1) | (b[off + y + 8] >> (7 - x) & 1) << 1; }
void tsetpx(int off, int x, int y, int c) {
    auto& b = tbuf(); uint8_t m = (uint8_t)(0x80 >> x);
    b[off + y] = (c & 1) ? (uint8_t)(b[off + y] | m) : (uint8_t)(b[off + y] & ~m);
    b[off + y + 8] = (c & 2) ? (uint8_t)(b[off + y + 8] | m) : (uint8_t)(b[off + y + 8] & ~m);
}
void tBegin() { tUndo.push_back({tSrc, {}}); if (tUndo.size() > 300) tUndo.erase(tUndo.begin()); }
void tSave(int off) { auto& b = tbuf(); if (off < 0 || off + 16 > (int)b.size() || tUndo.empty()) return; tUndo.back().parts.push_back({off, std::vector<uint8_t>(b.begin() + off, b.begin() + off + 16)}); }
void tUndoPop() {
    if (tUndo.empty()) { tMsg = L"Nothing to undo."; return; }
    TUndo u = std::move(tUndo.back()); tUndo.pop_back(); auto& b = u.src == 0 ? nes::chr : nes::prg;
    for (auto it = u.parts.rbegin(); it != u.parts.rend(); ++it) if (it->first + 16 <= (int)b.size()) memcpy(&b[it->first], it->second.data(), 16);
    tMsg = L"Undone.";
}
uint32_t tcol(int c) {
    if (tGray) { static const uint32_t g[4] = {0x101010, 0x6a6a6a, 0xb4b4b4, 0xffffff}; return 0xFF000000u | g[c & 3]; }
    uint32_t v = nes::PAL[nes::pram[c ? tPalSel * 4 + c : 0] & 63]; return (v & 0xFF00FF00u) | (v & 255) << 16 | (v >> 16 & 255);
}
void tClampSel() {
    tPage = std::max(0, std::min(tPage, tPages() - 1));
    tSelX = std::max(0, std::min(tSelX, 15)); tSelY = std::max(0, std::min(tSelY, 15));
    tSelW = std::max(1, std::min(tSelW, 16 - tSelX)); tSelH = std::max(1, std::min(tSelH, 16 - tSelY));
}
void tFillCombos() {
    SendMessageW(hTSrc, CB_RESETCONTENT, 0, 0);
    SendMessageW(hTSrc, CB_ADDSTRING, 0, (LPARAM)(nes::chrRam ? L"CHR RAM (live graphics memory)" : L"CHR ROM (graphics)"));
    SendMessageW(hTSrc, CB_ADDSTRING, 0, (LPARAM)L"PRG ROM (raw view, for CHR-RAM games)");
    SendMessageW(hTSrc, CB_SETCURSEL, tSrc, 0);
    SendMessageW(hTPage, CB_RESETCONTENT, 0, 0);
    for (int p = 0; p < tPages(); p++) { std::wstring s = fmt(L"Page %d  ($%05X-$%05X)", p, p * 4096, p * 4096 + 4095); SendMessageW(hTPage, CB_ADDSTRING, 0, (LPARAM)s.c_str()); }
    SendMessageW(hTPage, CB_SETCURSEL, tPage, 0);
}
void tHint() {
    if (tSrc == 0 && nes::chrRam) tMsg = L"CHR RAM edits are live but temporary: the game rewrites them. To change the ROM, edit the tiles in the PRG ROM view.";
    else if (tSrc == 1) tMsg = L"PRG view: tiles stored in program data. Reset the game (Ctrl+R) so it copies the edited tiles to CHR RAM.";
    else tMsg = L"";
}
void tilePut(int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < TW && y < TH) tPix[(size_t)y * TW + x] = c; }
void tileFill(int x, int y, int w, int h, uint32_t c) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) tilePut(x + i, y + j, c); }
void tileRender() {
    uint32_t face = GetSysColor(COLOR_BTNFACE); face = 0xFF000000u | (face & 255) << 16 | (face & 0xFF00) | (face >> 16 & 255);
    tPix.assign((size_t)TW * TH, face); tClampSel();
    // tile grid of the current 4 KB page
    tileFill(T_GX, T_GY, T_GW, T_GW, 0xFF303030u);
    for (int ty = 0; ty < 16; ty++) for (int tx = 0; tx < 16; tx++) {
        int ox = T_GX + 1 + tx * T_STRIDE, oy = T_GY + 1 + ty * T_STRIDE;
        if (!tileOk(tx, ty)) { tileFill(ox, oy, 24, 24, 0xFF181818u); continue; }
        int off = tileOff(tx, ty);
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) tileFill(ox + x * 3, oy + y * 3, 3, 3, tcol(tpx(off, x, y)));
    }
    { int x0 = T_GX + tSelX * T_STRIDE, y0 = T_GY + tSelY * T_STRIDE, w = tSelW * T_STRIDE + 1, h = tSelH * T_STRIDE + 1; const uint32_t sc = 0xFFFFE000u;
      tileFill(x0, y0, w, 2, sc); tileFill(x0, y0 + h - 2, w, 2, sc); tileFill(x0, y0, 2, h, sc); tileFill(x0 + w - 2, y0, 2, h, sc); }
    // big editing view of the first selected tile
    tileFill(T_EX, T_EY, 8 * T_CELL, 8 * T_CELL, 0xFF303030u);
    bool ok = tileOk(tSelX, tSelY); int eo = ok ? tileOff(tSelX, tSelY) : 0;
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) tileFill(T_EX + x * T_CELL, T_EY + y * T_CELL, T_CELL - 1, T_CELL - 1, ok ? tcol(tpx(eo, x, y)) : 0xFF181818u);
    // pen colours
    for (int c = 0; c < 4; c++) { int x = T_EX + c * 72; if (c == tPen) tileFill(x - 3, T_EY + 310 - 3, 66 + 6, 30 + 6, 0xFFFFE000u); tileFill(x, T_EY + 310, 66, 30, tcol(c)); }
    // the 8 palettes (4 background, 4 sprite)
    for (int p = 0; p < 8; p++) { int bx = T_EX + (p & 3) * 72, by = T_EY + 366 + (p >> 2) * 34; if (p == tPalSel && !tGray) tileFill(bx - 3, by - 3, 64 + 6, 24 + 6, 0xFFFFE000u);
        for (int c = 0; c < 4; c++) { uint32_t v = nes::PAL[nes::pram[c ? p * 4 + c : 0] & 63]; v = (v & 0xFF00FF00u) | (v & 255) << 16 | (v >> 16 & 255); tileFill(bx + c * 16, by, 16, 24, tGray ? 0xFF606060u : v); } }
}
// ---- clipboard (text: "FLIPNES-TILES w h" followed by 16 bytes per tile in hex) ----
bool clipSet(const std::string& s) {
    if (!OpenClipboard(hTile)) return false; EmptyClipboard(); HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, s.size() + 1); bool ok = false;
    if (g) { void* p = GlobalLock(g); if (p) { memcpy(p, s.c_str(), s.size() + 1); GlobalUnlock(g); ok = SetClipboardData(CF_TEXT, g) != nullptr; } if (!ok) GlobalFree(g); }
    CloseClipboard(); return ok;
}
std::string clipGet() {
    std::string s; if (!OpenClipboard(hTile)) return s; HANDLE h = GetClipboardData(CF_TEXT);
    if (h) { const char* p = (const char*)GlobalLock(h); if (p) { s.assign(p, strnlen(p, 1 << 20)); GlobalUnlock(h); } }
    CloseClipboard(); return s;
}
bool clipParse(const std::string& s, TileClip& c) {
    int w = 0, h = 0, n = 0; if (sscanf(s.c_str(), " FLIPNES-TILES %d %d%n", &w, &h, &n) < 2 || w < 1 || h < 1 || w > 16 || h > 16) return false;
    const char* p = s.c_str() + n; std::vector<uint8_t> d; size_t need = (size_t)w * h * 16;
    while (d.size() < need) { while (*p && isspace((unsigned char)*p)) p++; if (!isxdigit((unsigned char)p[0]) || !isxdigit((unsigned char)p[1])) break; char b[3] = {p[0], p[1], 0}; d.push_back((uint8_t)strtol(b, nullptr, 16)); p += 2; }
    if (d.size() != need) return false; c.w = w; c.h = h; c.d = d; return true;
}
void tCopy() {
    TileClip c; c.w = tSelW; c.h = tSelH; c.d.assign((size_t)c.w * c.h * 16, 0);
    for (int j = 0; j < c.h; j++) for (int i = 0; i < c.w; i++) if (tileOk(tSelX + i, tSelY + j)) memcpy(&c.d[((size_t)j * c.w + i) * 16], &tbuf()[tileOff(tSelX + i, tSelY + j)], 16);
    tClip = c; std::string s = "FLIPNES-TILES " + std::to_string(c.w) + " " + std::to_string(c.h) + "\n";
    for (int t = 0; t < c.w * c.h; t++) { char b[40]; for (int k = 0; k < 16; k++) snprintf(b + k * 2, 3, "%02X", c.d[(size_t)t * 16 + k]); s += b; s += "\n"; }
    clipSet(s); tMsg = fmt(L"Copied %d tile%s.", c.w * c.h, c.w * c.h == 1 ? L"" : L"s");
}
void tClear() {
    tBegin(); int n = 0;
    for (int j = 0; j < tSelH; j++) for (int i = 0; i < tSelW; i++) if (tileOk(tSelX + i, tSelY + j)) { int o = tileOff(tSelX + i, tSelY + j); tSave(o); memset(&tbuf()[o], 0, 16); n++; }
    if (!n) tUndo.pop_back(); tMsg = fmt(L"Cleared %d tile%s.", n, n == 1 ? L"" : L"s");
}
void tPaste() {
    TileClip c; if (!clipParse(clipGet(), c)) { if (tClip.w < 1) { tMsg = L"Nothing to paste: copy some tiles first."; return; } c = tClip; }
    tBegin(); int n = 0, skipped = 0;
    for (int j = 0; j < c.h; j++) for (int i = 0; i < c.w; i++) {
        int tx = tSelX + i, ty = tSelY + j; if (!tileOk(tx, ty)) { skipped++; continue; }
        int o = tileOff(tx, ty); tSave(o); memcpy(&tbuf()[o], &c.d[((size_t)j * c.w + i) * 16], 16); n++;
    }
    if (!n) tUndo.pop_back(); else { tSelW = std::max(1, std::min(c.w, 16 - tSelX)); tSelH = std::max(1, std::min(c.h, 16 - tSelY)); }
    tMsg = fmt(L"Pasted %d tile%s%s.", n, n == 1 ? L"" : L"s", skipped ? L" (the rest did not fit on this page)" : L"");
}
// mode 0 = flip horizontally, 1 = flip vertically, 2 = rotate 90 degrees clockwise; acts on the whole selected block
void tTransform(int mode) {
    int bw = tSelW * 8, bh = tSelH * 8;
    if (mode == 2 && tSelW != tSelH) { tMsg = L"Rotate needs a square selection (1x1, 2x2 ...)."; return; }
    for (int j = 0; j < tSelH; j++) for (int i = 0; i < tSelW; i++) if (!tileOk(tSelX + i, tSelY + j)) { tMsg = L"The selection runs past the end of the data."; return; }
    std::vector<uint8_t> px((size_t)bw * bh), out((size_t)bw * bh);
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) px[(size_t)y * bw + x] = (uint8_t)tpx(tileOff(tSelX + x / 8, tSelY + y / 8), x & 7, y & 7);
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) {
        uint8_t v = px[(size_t)y * bw + x];
        if (mode == 0) out[(size_t)y * bw + (bw - 1 - x)] = v; else if (mode == 1) out[(size_t)(bh - 1 - y) * bw + x] = v; else out[(size_t)x * bw + (bw - 1 - y)] = v;
    }
    tBegin(); for (int j = 0; j < tSelH; j++) for (int i = 0; i < tSelW; i++) tSave(tileOff(tSelX + i, tSelY + j));
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) tsetpx(tileOff(tSelX + x / 8, tSelY + y / 8), x & 7, y & 7, out[(size_t)y * bw + x]);
    tMsg = mode == 0 ? L"Flipped horizontally." : mode == 1 ? L"Flipped vertically." : L"Rotated 90 degrees.";
}
bool tHitGrid(int x, int y, int& tx, int& ty) {
    if (x < T_GX || y < T_GY || x >= T_GX + T_GW || y >= T_GY + T_GW) return false;
    tx = std::min(15, (x - T_GX) / T_STRIDE); ty = std::min(15, (y - T_GY) / T_STRIDE); return true;
}
void tPaintAt(int x, int y, int pen) {
    int px = (x - T_EX) / T_CELL, py = (y - T_EY) / T_CELL; if (x < T_EX || y < T_EY || px < 0 || py < 0 || px > 7 || py > 7 || !tileOk(tSelX, tSelY)) return;
    tsetpx(tileOff(tSelX, tSelY), px, py, pen);
}
void tSelectTo(int tx, int ty) {
    tSelX = std::min(tAncX, tx); tSelY = std::min(tAncY, ty); tSelW = std::abs(tx - tAncX) + 1; tSelH = std::abs(ty - tAncY) + 1;
}
void tMoveSel(int dx, int dy) {
    tAncX = std::max(0, std::min(15, tSelX + dx)); tAncY = std::max(0, std::min(15, tSelY + dy)); tSelX = tAncX; tSelY = tAncY; tSelW = tSelH = 1;
}
void tSetPage(int p) { tPage = std::max(0, std::min(p, tPages() - 1)); SendMessageW(hTPage, CB_SETCURSEL, tPage, 0); }
LRESULT CALLBACK tileProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE: SetTimer(h, 1, 100, nullptr); return 0;
        case WM_TIMER: tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); if (tPix.empty()) tileRender();
            BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = TW; bi.bmiHeader.biHeight = -TH; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
            SetDIBitsToDevice(dc, 0, 0, TW, TH, 0, 0, 0, TH, tPix.data(), &bi, DIB_RGB_COLORS);
            HGDIOBJ of = SelectObject(dc, guiFont()); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
            std::wstring info = tileOk(tSelX, tSelY) ? fmt(L"Tile $%02X on page %d  -  data offset $%05X%s", tSelY * 16 + tSelX, tPage, tileOff(tSelX, tSelY), (tSelW > 1 || tSelH > 1) ? fmt(L"   (%dx%d tiles selected)", tSelW, tSelH).c_str() : L"") : L"(no data at this position)";
            TextOutW(dc, T_EX, 14, info.c_str(), (int)info.size());
            for (int c = 0; c < 4; c++) { std::wstring s = fmt(L"%d", c); uint32_t v = tcol(c); int lum = (int)((v >> 16 & 255) * 3 + (v >> 8 & 255) * 6 + (v & 255)) / 10; SetTextColor(dc, lum > 110 ? RGB(0, 0, 0) : RGB(255, 255, 255)); TextOutW(dc, T_EX + c * 72 + 4, T_EY + 313, s.c_str(), 1); }
            SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
            { const wchar_t* a = L"Pen colour (keys 0-3):"; TextOutW(dc, T_EX, T_EY + 292, a, (int)wcslen(a)); const wchar_t* b = L"Palette (click to choose; sprite palettes in the second row):"; TextOutW(dc, T_EX, T_EY + 346, b, (int)wcslen(b)); }
            const wchar_t* hint = L"Left-drag: paint   Right-click: pick colour   Shift+click or drag in the grid: select several tiles   Ctrl+C / X / V   Del   Ctrl+Z   PgUp/PgDn: page";
            TextOutW(dc, 8, 536, hint, (int)wcslen(hint)); if (!tMsg.empty()) { SetTextColor(dc, RGB(160, 0, 0)); TextOutW(dc, 8, 520, tMsg.c_str(), (int)tMsg.size()); }
            SelectObject(dc, of); EndPaint(h, &ps); return 0;
        }
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: {
            SetFocus(h); int x = (short)LOWORD(l), y = (short)HIWORD(l), tx, ty; bool left = m == WM_LBUTTONDOWN;
            if (tHitGrid(x, y, tx, ty)) {
                if (!left) return 0;
                if (!(GetKeyState(VK_SHIFT) & 0x8000)) { tAncX = tx; tAncY = ty; } tSelectTo(tx, ty); tDrag = 1; SetCapture(h); tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
            }
            if (x >= T_EX && y >= T_EY && x < T_EX + 8 * T_CELL && y < T_EY + 8 * T_CELL) {
                if (!tileOk(tSelX, tSelY)) return 0;
                int px = (x - T_EX) / T_CELL, py = (y - T_EY) / T_CELL;
                if (!left) { tPen = tpx(tileOff(tSelX, tSelY), px, py); }                    // right click picks the colour
                else { tBegin(); tSave(tileOff(tSelX, tSelY)); tPaintAt(x, y, tPen); tDrag = 2; SetCapture(h); }
                tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
            }
            if (left && x >= T_EX && x < T_EX + 4 * 72 && y >= T_EY + 310 && y < T_EY + 330) { int c = (x - T_EX) / 72; if (x - T_EX - c * 72 < 66) tPen = c; }
            if (left && y >= T_EY + 366 && y < T_EY + 366 + 2 * 34 && x >= T_EX && x < T_EX + 4 * 72) { int col = (x - T_EX) / 72, row = (y - T_EY - 366) / 34; if (x - T_EX - col * 72 < 64 && (y - T_EY - 366) % 34 < 24) { tPalSel = row * 4 + col; tGray = false; SendMessageW(GetDlgItem(h, ID_TGRAY), BM_SETCHECK, BST_UNCHECKED, 0); } }
            tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
        }
        case WM_MOUSEMOVE: {
            int x = (short)LOWORD(l), y = (short)HIWORD(l);
            if (tDrag == 1) { int tx = std::max(0, std::min(15, (x - T_GX) / T_STRIDE)), ty = std::max(0, std::min(15, (y - T_GY) / T_STRIDE)); if (x < T_GX) tx = 0; if (y < T_GY) ty = 0; tSelectTo(tx, ty); }
            else if (tDrag == 2) tPaintAt(x, y, tPen); else return 0;
            tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
        }
        case WM_LBUTTONUP: if (tDrag) { tDrag = 0; ReleaseCapture(); } return 0;
        case WM_CAPTURECHANGED: tDrag = 0; return 0;
        case WM_MOUSEWHEEL: tSetPage(tPage - GET_WHEEL_DELTA_WPARAM(w) / 120); tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        case WM_KEYDOWN: {
            bool ctl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctl && w == 'C') tCopy(); else if (ctl && w == 'X') { tCopy(); tClear(); tMsg = L"Cut."; } else if (ctl && w == 'V') tPaste(); else if (ctl && w == 'Z') tUndoPop();
            else if (w == VK_DELETE) tClear();
            else if (w == VK_LEFT) tMoveSel(-1, 0); else if (w == VK_RIGHT) tMoveSel(1, 0); else if (w == VK_UP) tMoveSel(0, -1); else if (w == VK_DOWN) tMoveSel(0, 1);
            else if (w == VK_PRIOR) tSetPage(tPage - 1); else if (w == VK_NEXT) tSetPage(tPage + 1);
            else if (w >= '0' && w <= '3') tPen = (int)(w - '0'); else if (w >= VK_NUMPAD0 && w <= VK_NUMPAD3) tPen = (int)(w - VK_NUMPAD0);
            else return DefWindowProcW(h, m, w, l);
            tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(w), code = HIWORD(w);
            if (id == ID_TSRC && code == CBN_SELCHANGE) { tSrc = (int)SendMessageW(hTSrc, CB_GETCURSEL, 0, 0); tPage = 0; tSelX = tSelY = 0; tSelW = tSelH = 1; tAncX = tAncY = 0; tFillCombos(); tHint(); }
            else if (id == ID_TPAGE && code == CBN_SELCHANGE) tPage = (int)SendMessageW(hTPage, CB_GETCURSEL, 0, 0);
            else if (id == ID_TCOPY) tCopy(); else if (id == ID_TCUT) { tCopy(); tClear(); tMsg = L"Cut."; } else if (id == ID_TPASTE) tPaste(); else if (id == ID_TCLEAR) tClear();
            else if (id == ID_TFLIPH) tTransform(0); else if (id == ID_TFLIPV) tTransform(1); else if (id == ID_TROT) tTransform(2); else if (id == ID_TUNDO) tUndoPop();
            else if (id == ID_TGRAY) tGray = SendMessageW((HWND)l, BM_GETCHECK, 0, 0) == BST_CHECKED;
            else if (id == ID_TSAVE) { int r = saveRomDialog(h); if (r == 1) tMsg = L"ROM saved (includes your tile edits)."; else if (r == -1) tMsg = L"Could not write the file."; if (r == 1 && tSrc == 0 && nes::chrRam) tMsg = L"ROM saved. CHR RAM edits are not part of it; edit the PRG ROM view for that."; }
            else break;
            SetFocus(h); tileRender(); InvalidateRect(h, nullptr, FALSE); return 0;
        }
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: KillTimer(h, 1); hTile = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}
void tileRomChanged() { if (!hTile) return; tUndo.clear(); tSrc = 0; tPage = 0; tSelX = tSelY = 0; tSelW = tSelH = 1; tAncX = tAncY = 0; tFillCombos(); tHint(); }
void showTiles(HWND) {
    if (hTile) { SetForegroundWindow(hTile); return; }
    regClass(L"FlipNESTiles", tileProc); tSrc = 0; tPage = 0; tSelX = tSelY = 0; tSelW = tSelH = 1; tAncX = tAncY = 0; tDrag = 0; tUndo.clear(); tPix.clear();
    RECT r = {0, 0, TW, TH}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN; AdjustWindowRect(&r, st, FALSE);
    hTile = CreateWindowExW(0, L"FlipNESTiles", L"Tile editor", st | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, hInst, nullptr);
    hTSrc = makeCtl(hTile, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 8, 8, 230, 300, ID_TSRC); hTPage = makeCtl(hTile, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 246, 8, 170, 300, ID_TPAGE);
    tFillCombos();
    makeCtl(hTile, L"BUTTON", L"Copy", BS_PUSHBUTTON, 8, 452, 92, 26, ID_TCOPY); makeCtl(hTile, L"BUTTON", L"Cut", BS_PUSHBUTTON, 106, 452, 92, 26, ID_TCUT);
    makeCtl(hTile, L"BUTTON", L"Paste", BS_PUSHBUTTON, 204, 452, 92, 26, ID_TPASTE); makeCtl(hTile, L"BUTTON", L"Clear", BS_PUSHBUTTON, 302, 452, 92, 26, ID_TCLEAR);
    makeCtl(hTile, L"BUTTON", L"Flip horizontal", BS_PUSHBUTTON, 8, 484, 92, 26, ID_TFLIPH); makeCtl(hTile, L"BUTTON", L"Flip vertical", BS_PUSHBUTTON, 106, 484, 92, 26, ID_TFLIPV);
    makeCtl(hTile, L"BUTTON", L"Rotate 90\u00b0", BS_PUSHBUTTON, 204, 484, 92, 26, ID_TROT); makeCtl(hTile, L"BUTTON", L"Undo", BS_PUSHBUTTON, 302, 484, 92, 26, ID_TUNDO);
    makeCtl(hTile, L"BUTTON", L"Save ROM...", BS_PUSHBUTTON, T_EX, 468, 110, 26, ID_TSAVE); makeCtl(hTile, L"BUTTON", L"Grey colours (ignore game palette)", BS_AUTOCHECKBOX, T_EX, 498, 280, 20, ID_TGRAY);
    tHint(); tileRender(); SetFocus(hTile);
}


// ---- cheats ---------------------------------------------------------------------------------------------------
namespace {
HWND hCht = nullptr, hList, hCode; std::vector<nes::Cheat> cheats; bool populating = false;
std::wstring chtPath() { return dataDir + L"\\cheats\\" + W(nes::romId) + L".txt"; }
void chtSave() { std::string s; for (auto& c : cheats) s += std::string(c.on ? "1|" : "0|") + c.text + "|" + c.name + "\n"; makeDirs(dataDir + L"\\cheats"); writeFile(chtPath(), s.data(), s.size()); nes::cheatsApply(cheats); }
void chtLoad() {
    cheats.clear(); std::vector<uint8_t> d; if (!nes::romId.empty() && readFile(chtPath(), d)) { std::string s((char*)d.data(), d.size()); size_t i = 0; while (i < s.size()) { size_t j = s.find('\n', i); if (j == std::string::npos) j = s.size(); std::string l = s.substr(i, j - i); i = j + 1; if (l.size() > 2 && l[1] == '|') { size_t k = l.find('|', 2); std::string code = l.substr(2, k == std::string::npos ? std::string::npos : k - 2), name = k == std::string::npos ? "" : l.substr(k + 1); nes::Cheat c; std::string err; if (nes::cheatParse(code + " " + name, c, err)) { c.on = l[0] == '1'; cheats.push_back(c); } } } }
    nes::cheatsApply(cheats);
}
void chtFill() {
    if (!hCht) return; populating = true; ListView_DeleteAllItems(hList);
    for (size_t i = 0; i < cheats.size(); i++) { LVITEMW it = {}; it.mask = LVIF_TEXT; it.iItem = (int)i; std::wstring t = W(cheats[i].text); it.pszText = (LPWSTR)t.c_str(); ListView_InsertItem(hList, &it); std::wstring n = W(cheats[i].name); ListView_SetItemText(hList, (int)i, 1, (LPWSTR)n.c_str()); wchar_t a[32]; _snwprintf(a, 32, L"$%04X = %02X%s", cheats[i].a, cheats[i].v, cheats[i].c >= 0 ? L" (if cmp)" : L""); ListView_SetItemText(hList, (int)i, 2, a); ListView_SetCheckState(hList, (int)i, cheats[i].on); }
    populating = false;
}
LRESULT CALLBACK chtProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_COMMAND: {
            int id = LOWORD(w);
            if (id == 20) {   // add
                wchar_t b[256]; GetWindowTextW(hCode, b, 256); std::string line = U8(b); nes::Cheat c; std::string err; if (line.find_first_not_of(" \t") == std::string::npos) return 0;
                if (!nes::cheatParse(line, c, err)) { MessageBoxW(h, (L"That code was not accepted: " + W(err) + L".\n\nUse a Game Genie code (6 or 8 letters, like SXIOPO) or a hex code (AAAA:VV or AAAA?CC:VV). Add a description after the code if you like.").c_str(), L"Cheats", MB_ICONWARNING); return 0; }
                if (c.name.empty()) c.name = "(no description)"; c.on = true; cheats.push_back(c); chtSave(); chtFill(); SetWindowTextW(hCode, L""); return 0;
            }
            if (id == 21) { int i = ListView_GetNextItem(hList, -1, LVNI_SELECTED); if (i >= 0 && i < (int)cheats.size()) { cheats.erase(cheats.begin() + i); chtSave(); chtFill(); } return 0; }
            if (id == 22) { if (!cheats.empty() && MessageBoxW(h, L"Remove all cheats for this game?", L"Cheats", MB_YESNO | MB_ICONQUESTION) == IDYES) { cheats.clear(); chtSave(); chtFill(); } return 0; }
            if (id == 23) { DestroyWindow(h); return 0; }
            break;
        }
        case WM_NOTIFY: {
            NMHDR* nh = (NMHDR*)l;
            if (nh->hwndFrom == hList && nh->code == LVN_ITEMCHANGED && !populating) { NMLISTVIEW* nm = (NMLISTVIEW*)l; if ((nm->uChanged & LVIF_STATE) && ((nm->uNewState ^ nm->uOldState) & LVIS_STATEIMAGEMASK) && nm->iItem >= 0 && nm->iItem < (int)cheats.size()) { cheats[nm->iItem].on = ((nm->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2; chtSave(); } }
            return 0;
        }
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: hCht = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}
void showCheats(HWND owner) {
    if (hCht) { SetForegroundWindow(hCht); return; }
    if (!nes::running) { MessageBoxW(owner, L"Load a game first, then add cheats for it.", L"Cheats", MB_ICONINFORMATION); return; }
    regClass(L"FlipNESCheats", chtProc); RECT r = {0, 0, 560, 330}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX; AdjustWindowRect(&r, st, FALSE);
    hCht = CreateWindowExW(0, L"FlipNESCheats", L"Cheats", st | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, owner, nullptr, hInst, nullptr);
    hList = makeCtl(hCht, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP, 10, 10, 540, 220, 30);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    LVCOLUMNW col = {}; col.mask = LVCF_TEXT | LVCF_WIDTH; col.pszText = (LPWSTR)L"Code"; col.cx = 110; ListView_InsertColumn(hList, 0, &col); col.pszText = (LPWSTR)L"Description"; col.cx = 280; ListView_InsertColumn(hList, 1, &col); col.pszText = (LPWSTR)L"Effect"; col.cx = 130; ListView_InsertColumn(hList, 2, &col);
    makeCtl(hCht, L"STATIC", L"New code (Game Genie like SXIOPO, or hex like 075A:09; text after the code is the description):", 0, 10, 240, 540, 16, 0);
    hCode = makeCtl(hCht, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 10, 260, 420, 24, 31);
    makeCtl(hCht, L"BUTTON", L"Add", BS_DEFPUSHBUTTON | WS_TABSTOP, 438, 259, 112, 26, 20);
    makeCtl(hCht, L"BUTTON", L"Remove selected", BS_PUSHBUTTON | WS_TABSTOP, 10, 294, 120, 26, 21); makeCtl(hCht, L"BUTTON", L"Remove all", BS_PUSHBUTTON | WS_TABSTOP, 138, 294, 90, 26, 22); makeCtl(hCht, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, 470, 294, 80, 26, 23);
    chtFill();
}

// ---- assembler ------------------------------------------------------------------------------------------------------------------
// Tools > Assembler: type 6502 code (Mesen-style syntax, see src/asm6502.h), it is assembled as you type, and "Apply" patches the running game
// (PRG ROM image, RAM). "Load code from game" fills the editor with the disassembly of what is there now, so a few instructions can be edited in place.
namespace {
HWND hAsm = nullptr, hAsmCode, hAsmList, hAsmAddr, hAsmCount, hAsmStatus, hAsmPad, hAsmCapSrc, hAsmCapList, hAsmBtnApply, hAsmBtnUndo, hAsmBtnSave, hAsmBtnClose, hAsmBtnLoad, hAsmBtnHelp, hAsmLblAddr, hAsmLblCount;
HFONT asmFont = nullptr; WNDPROC asmEditOld = nullptr;
enum { ID_ACODE = 10, ID_ALIST, ID_AADDR, ID_ACOUNT, ID_ALOAD, ID_AHELP, ID_APAD, ID_AAPPLY, ID_AUNDO, ID_ASAVE, ID_ACLOSE, ID_ASTATUS, ID_ATIMER = 2 };
asm6502::Result asmRes; int asmStart = -1;                         // result of the last assembly, start address it used (-1 = the address box is not valid)
int asmOrigAddr = -1, asmOrigLen = 0;                              // code that "Load code from game" put in the editor (for the size comparison and NOP padding)
struct PatchByte { int addr, kind, off; uint8_t old; };           // kind 1 = RAM, 2 = PRG ROM (off = index into the PRG image)
std::vector<std::vector<PatchByte>> asmUndo;

std::wstring asmText(HWND h) { int n = GetWindowTextLengthW(h); std::vector<wchar_t> b((size_t)n + 2, 0); GetWindowTextW(h, b.data(), n + 1); return std::wstring(b.data()); }
int asmParseAddr() {                                               // hex, optional $ or 0x; -1 if it is not a valid 16 bit address
    std::wstring t = asmText(hAsmAddr); std::wstring d; for (wchar_t c : t) if (c != L' ' && c != L'\t') d += c;
    if (!d.empty() && d[0] == L'$') d.erase(0, 1); else if (d.size() > 2 && d[0] == L'0' && (d[1] == L'x' || d[1] == L'X')) d.erase(0, 2);
    if (d.empty() || d.size() > 4) return -1;
    for (wchar_t c : d) { if (!iswxdigit(c)) return -1; }
    return (int)wcstol(d.c_str(), nullptr, 16);
}
std::wstring asmTarget(int addr) {                                 // what the first byte of a block would be written to
    if (addr < 0x2000) return L"RAM";
    if (addr >= 0x6000) { int o = nes::cpuPrgOffset(addr); if (o >= 0) return fmt(L"PRG ROM offset $%X", o); if (addr < 0x8000 || nes::mapper == 20) return L"work RAM"; }
    return L"not writable memory";
}
void asmReassemble() {
    if (!hAsm) return;
    asmStart = asmParseAddr();
    if (asmStart < 0) { asmRes = asm6502::Result(); SetWindowTextW(hAsmList, L""); SetWindowTextW(hAsmStatus, L"Type the start address as 1-4 hex digits (for example 8000)."); EnableWindow(hAsmBtnApply, FALSE); return; }
    asmRes = asm6502::assemble(U8(asmText(hAsmCode)), asmStart);
    std::string out; std::map<int, std::string> errAt; for (auto& e : asmRes.errors) if (!errAt.count(e.line)) errAt[e.line] = e.text;
    for (auto& it : asmRes.items) {
        char b[64];
        if (errAt.count(it.line)) out += "   ^ " + errAt[it.line];
        else if (!it.bytes.empty()) {
            snprintf(b, sizeof b, "%04X ", it.addr); out += b;
            for (size_t i = 0; i < it.bytes.size() && i < 6; i++) { snprintf(b, sizeof b, " %02X", it.bytes[i]); out += b; }
            if (it.bytes.size() > 6) out += " ...";
        } else if (it.shown) { snprintf(b, sizeof b, "%04X", it.addr); out += b; }
        out += "\r\n";
    }
    SetWindowTextW(hAsmList, W(out).c_str());
    SendMessageW(hAsmList, EM_LINESCROLL, 0, (LPARAM)((int)SendMessageW(hAsmCode, EM_GETFIRSTVISIBLELINE, 0, 0) - (int)SendMessageW(hAsmList, EM_GETFIRSTVISIBLELINE, 0, 0)));

    std::wstring st; bool ok = asmRes.ok();
    if (!ok) {
        const auto& e = asmRes.errors[0]; st = fmt(L"Line %d: %ls", e.line, W(e.text).c_str());
        if (asmRes.errors.size() > 1) st += fmt(L"  (%d more error%ls)", (int)asmRes.errors.size() - 1, asmRes.errors.size() == 2 ? L"" : L"s");
    } else if (asmRes.total == 0) st = L"Nothing to assemble yet.";
    else {
        const auto& g = asmRes.segments[0];
        if (asmRes.segments.size() == 1) st = fmt(L"%d byte%ls at $%04X-$%04X (%ls).", asmRes.total, asmRes.total == 1 ? L"" : L"s", g.addr, g.addr + (int)g.bytes.size() - 1, asmTarget(g.addr).c_str());
        else st = fmt(L"%d bytes in %d blocks, the first at $%04X (%ls).", asmRes.total, (int)asmRes.segments.size(), g.addr, asmTarget(g.addr).c_str());
        if (asmOrigLen > 0 && asmRes.segments.size() == 1 && g.addr == asmOrigAddr) {
            int d = asmRes.total - asmOrigLen;
            if (d == 0) st += L" Same size as the original code.";
            else if (d < 0) st += SendMessageW(hAsmPad, BM_GETCHECK, 0, 0) == BST_CHECKED ? fmt(L" %d byte%ls shorter than the original: padded with NOP.", -d, d == -1 ? L"" : L"s") : fmt(L" %d byte%ls shorter than the original.", -d, d == -1 ? L"" : L"s");
            else st += fmt(L" WARNING: %d byte%ls longer than the original code, the following instructions get overwritten.", d, d == 1 ? L"" : L"s");
        }
    }
    SetWindowTextW(hAsmStatus, st.c_str());
    EnableWindow(hAsmBtnApply, ok && asmRes.total > 0);
    EnableWindow(hAsmBtnUndo, !asmUndo.empty());
}
void asmLoad() {
    int a = asmParseAddr(); if (a < 0) { MessageBoxW(hAsm, L"Type the start address as 1-4 hex digits first.", L"Assembler", MB_ICONINFORMATION); return; }
    int n = _wtoi(asmText(hAsmCount).c_str()); if (n < 1) n = 1; if (n > 512) n = 512;
    std::string t; int pc = a, total = 0;
    for (int i = 0; i < n && total < 0x10000 - a; i++) { int sz = 1; t += "    " + asm6502::disassemble(pc, nes::cpuPeek, &sz) + "\r\n"; pc += sz; total += sz; if (pc > 0xffff) break; }
    asmOrigAddr = a; asmOrigLen = total; SetWindowTextW(hAsmCode, W(t).c_str()); asmReassemble();
}
void asmRevert(std::vector<PatchByte>& g) {
    for (size_t i = g.size(); i-- > 0;) { PatchByte& b = g[i]; if (b.kind == 2) { if (b.off >= 0 && (size_t)b.off < nes::prg.size()) nes::prg[b.off] = b.old; } else nes::cpuWriteCode(b.addr, b.old); }
}
void asmApply() {
    asmReassemble();
    if (!asmRes.ok()) { MessageBoxW(hAsm, L"Fix the errors first (they are listed next to each line).", L"Assembler", MB_ICONWARNING); return; }
    if (asmRes.total == 0) return;
    std::vector<asm6502::Segment> segs = asmRes.segments;
    bool sameBlock = asmOrigLen > 0 && segs.size() == 1 && segs[0].addr == asmOrigAddr;
    if (sameBlock && (int)segs[0].bytes.size() < asmOrigLen && SendMessageW(hAsmPad, BM_GETCHECK, 0, 0) == BST_CHECKED) segs[0].bytes.resize(asmOrigLen, 0xEA);   // NOP out what is left of the old code
    if (sameBlock && (int)segs[0].bytes.size() > asmOrigLen) {
        std::wstring m = fmt(L"The new code is %d byte(s) longer than the %d byte(s) it replaces, so the instructions after it will be overwritten. Apply anyway?", (int)segs[0].bytes.size() - asmOrigLen, asmOrigLen);
        if (MessageBoxW(hAsm, m.c_str(), L"Assembler", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    }
    std::vector<PatchByte> done; int bad = -1;
    for (auto& sg : segs) {
        for (size_t i = 0; i < sg.bytes.size() && bad < 0; i++) {
            int a = (sg.addr + (int)i) & 0xffff; PatchByte pb = {a, 0, -1, (uint8_t)nes::cpuPeek(a)};
            if (a >= 0x6000) pb.off = nes::cpuPrgOffset(a);
            pb.kind = nes::cpuWriteCode(a, sg.bytes[i]); if (pb.kind == 0) { bad = a; break; }
            done.push_back(pb);
        }
        if (bad >= 0) break;
    }
    if (bad >= 0) { asmRevert(done); std::wstring m = fmt(L"Address $%04X is not RAM or PRG ROM that can be written here, so nothing was changed.", bad); MessageBoxW(hAsm, m.c_str(), L"Assembler", MB_ICONWARNING); return; }
    int n = 0; for (auto& sg : segs) n += (int)sg.bytes.size();
    asmUndo.push_back(done); if (asmUndo.size() > 50) asmUndo.erase(asmUndo.begin());
    if (sameBlock) asmOrigLen = (int)segs[0].bytes.size();     // what is in the game now is the new original
    std::wstring m = fmt(L"Wrote %d byte%ls at $%04X (%ls).", n, n == 1 ? L"" : L"s", segs[0].addr, asmTarget(segs[0].addr).c_str());
    asmReassemble(); SetWindowTextW(hAsmStatus, (m + L"  \"Save ROM...\" keeps the change; \"Undo last apply\" takes it back.").c_str()); setStatus(m);
}
void asmUndoLast() {
    if (asmUndo.empty()) return;
    asmRevert(asmUndo.back()); asmUndo.pop_back(); asmReassemble(); SetWindowTextW(hAsmStatus, L"The last apply was undone.");
}
void asmHelp() {
    MessageBoxW(hAsm,
        L"One instruction per line, the syntax of the Mesen debugger's assembler:\n\n"
        L"  LDA #$10   LDA #16   LDA #%00010000     immediate (hex / decimal / binary)\n"
        L"  LDA $10   LDA $10,X   LDX $10,Y           zero page (1-2 hex digits)\n"
        L"  LDA $1234   LDA $1234,X   LDA $1234,Y     absolute (3-4 hex digits)\n"
        L"  LDA ($10,X)   LDA ($10),Y   JMP ($1234)   indirect\n"
        L"  ASL A  (or just ASL)                              accumulator\n"
        L"  BNE label   BNE $8010                           branches take an address and become relative\n"
        L"  name:                                              label (alone on a line or before an instruction)\n"
        L"  .byte $12,$34   .db 1,2,3                      raw bytes (also \"text\" and 'c')\n"
        L"  ; comment\n\n"
        L"Also supported: .word / .dw, .org $addr, label+1, #<label and #>label, and the unofficial opcodes (SLO, LAX, DCP, ...).\n\n"
        L"Apply writes the bytes at the start address into the running game: PRG ROM is patched in the image that Save ROM writes out (the bank that is mapped right now), RAM is written directly. "
        L"If the code was loaded with \"Load code from game\", a shorter result is padded with NOP and a longer one asks first.\n\nCtrl+Enter applies.",
        L"Assembler syntax", MB_ICONINFORMATION);
}
void asmLayout(int W_, int H_) {
    const int m = 10, top = 58, bottom = 84; int codeW = (W_ - 3 * m) * 58 / 100, listW = W_ - 3 * m - codeW, h = std::max(60, H_ - top - bottom);
    MoveWindow(hAsmCode, m, top, codeW, h, TRUE); MoveWindow(hAsmList, 2 * m + codeW, top, listW, h, TRUE);
    MoveWindow(hAsmCapSrc, m, top - 18, codeW, 16, TRUE); MoveWindow(hAsmCapList, 2 * m + codeW, top - 18, listW, 16, TRUE);
    int y = top + h + 4; MoveWindow(hAsmStatus, m, y, W_ - 2 * m, 34, TRUE); y += 40;
    MoveWindow(hAsmPad, m, y + 3, 300, 22, TRUE);
    int x = W_ - m; auto place = [&](HWND b, int w) { x -= w; MoveWindow(b, x, y, w, 26, TRUE); x -= 6; };
    place(hAsmBtnClose, 70); place(hAsmBtnSave, 92); place(hAsmBtnUndo, 112); place(hAsmBtnApply, 112);
}
LRESULT CALLBACK asmEditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (m == WM_KEYDOWN && ctrl && w == 'A') { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
    if (m == WM_KEYDOWN && ctrl && w == VK_RETURN) { SendMessageW(GetParent(h), WM_COMMAND, ID_AAPPLY, 0); return 0; }
    if (m == WM_CHAR && ctrl && w == '\n') return 0;               // Ctrl+Enter also produces a line feed character
    return CallWindowProcW(asmEditOld, h, m, w, l);
}
LRESULT CALLBACK asmProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_COMMAND: {
            if (!hAsm) break;
            int id = LOWORD(w), note = HIWORD(w);
            if ((id == ID_ACODE || id == ID_AADDR) && note == EN_CHANGE) { SetTimer(h, ID_ATIMER, 120, nullptr); return 0; }
            if (id == ID_ACODE && (note == EN_VSCROLL)) { SendMessageW(hAsmList, EM_LINESCROLL, 0, (LPARAM)((int)SendMessageW(hAsmCode, EM_GETFIRSTVISIBLELINE, 0, 0) - (int)SendMessageW(hAsmList, EM_GETFIRSTVISIBLELINE, 0, 0))); return 0; }
            if (id == ID_APAD && note == BN_CLICKED) { cfg.set("asm_pad", SendMessageW(hAsmPad, BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0); asmReassemble(); return 0; }
            if (id == ID_ALOAD) { asmLoad(); return 0; }
            if (id == ID_AAPPLY) { asmApply(); return 0; }
            if (id == ID_AUNDO) { asmUndoLast(); return 0; }
            if (id == ID_AHELP) { asmHelp(); return 0; }
            if (id == ID_ASAVE) { int r = saveRomDialog(h); if (r == 1) SetWindowTextW(hAsmStatus, L"ROM saved (includes the assembled code)."); else if (r == -1) SetWindowTextW(hAsmStatus, L"Could not write the file."); return 0; }
            if (id == ID_ACLOSE) { DestroyWindow(h); return 0; }
            break;
        }
        case WM_TIMER: if (w == ID_ATIMER) { KillTimer(h, ID_ATIMER); if (hAsm) asmReassemble(); } return 0;
        case WM_SIZE: if (hAsm && w != SIZE_MINIMIZED) asmLayout(LOWORD(l), HIWORD(l)); return 0;
        case WM_GETMINMAXINFO: { MINMAXINFO* mi = (MINMAXINFO*)l; mi->ptMinTrackSize.x = 620; mi->ptMinTrackSize.y = 400; return 0; }
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: KillTimer(h, ID_ATIMER); hAsm = nullptr; if (asmFont) { DeleteObject(asmFont); asmFont = nullptr; } asmUndo.clear(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}
void showAssembler(HWND) {
    if (hAsm) { if (IsIconic(hAsm)) ShowWindow(hAsm, SW_RESTORE); SetForegroundWindow(hAsm); return; }
    regClass(L"FlipNESAsm", asmProc);
    asmFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    RECT r = {0, 0, 820, 560}; DWORD st = WS_OVERLAPPEDWINDOW; AdjustWindowRect(&r, st, FALSE);
    hAsm = CreateWindowExW(0, L"FlipNESAsm", L"Assembler", st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, hInst, nullptr);
    hAsmLblAddr = makeCtl(hAsm, L"STATIC", L"Start address: $", 0, 10, 12, 100, 16, 0);
    wchar_t pcs[8]; _snwprintf(pcs, 8, L"%04X", nes::cpuRegs().pc & 0xffff);
    hAsmAddr = makeCtl(hAsm, L"EDIT", pcs, WS_BORDER | ES_AUTOHSCROLL | ES_UPPERCASE | WS_TABSTOP, 112, 8, 56, 22, ID_AADDR); SendMessageW(hAsmAddr, EM_SETLIMITTEXT, 6, 0);
    hAsmLblCount = makeCtl(hAsm, L"STATIC", L"Instructions:", 0, 184, 12, 76, 16, 0);
    hAsmCount = makeCtl(hAsm, L"EDIT", L"8", WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER | WS_TABSTOP, 262, 8, 40, 22, ID_ACOUNT);
    hAsmBtnLoad = makeCtl(hAsm, L"BUTTON", L"Load code from game", BS_PUSHBUTTON | WS_TABSTOP, 312, 7, 140, 24, ID_ALOAD);
    hAsmBtnHelp = makeCtl(hAsm, L"BUTTON", L"Syntax help", BS_PUSHBUTTON | WS_TABSTOP, 460, 7, 90, 24, ID_AHELP);
    hAsmCapSrc = makeCtl(hAsm, L"STATIC", L"Source (assembled as you type)", 0, 10, 40, 300, 16, 0); hAsmCapList = makeCtl(hAsm, L"STATIC", L"Address and bytes", 0, 470, 40, 200, 16, 0);
    const DWORD ed = WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL;
    hAsmCode = makeCtl(hAsm, L"EDIT", L"", ed | WS_HSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN | WS_TABSTOP, 10, 58, 450, 380, ID_ACODE);
    hAsmList = makeCtl(hAsm, L"EDIT", L"", ed | WS_HSCROLL | ES_AUTOHSCROLL | ES_READONLY, 470, 58, 340, 380, ID_ALIST);
    for (HWND e : {hAsmCode, hAsmList}) SendMessageW(e, WM_SETFONT, (WPARAM)asmFont, TRUE);
    SendMessageW(hAsmCode, EM_SETLIMITTEXT, 1 << 20, 0);
    asmEditOld = (WNDPROC)SetWindowLongPtrW(hAsmCode, GWLP_WNDPROC, (LONG_PTR)asmEditProc);
    hAsmStatus = makeCtl(hAsm, L"STATIC", L"", SS_LEFT, 10, 444, 790, 34, ID_ASTATUS);
    hAsmPad = makeCtl(hAsm, L"BUTTON", L"Fill left-over bytes with NOP", BS_AUTOCHECKBOX | WS_TABSTOP, 10, 484, 260, 22, ID_APAD); SendMessageW(hAsmPad, BM_SETCHECK, cfg.geti("asm_pad", 1) ? BST_CHECKED : BST_UNCHECKED, 0);
    hAsmBtnApply = makeCtl(hAsm, L"BUTTON", L"Apply to game", BS_DEFPUSHBUTTON | WS_TABSTOP, 400, 480, 112, 26, ID_AAPPLY);
    hAsmBtnUndo = makeCtl(hAsm, L"BUTTON", L"Undo last apply", BS_PUSHBUTTON | WS_TABSTOP, 520, 480, 112, 26, ID_AUNDO);
    hAsmBtnSave = makeCtl(hAsm, L"BUTTON", L"Save ROM...", BS_PUSHBUTTON | WS_TABSTOP, 640, 480, 92, 26, ID_ASAVE);
    hAsmBtnClose = makeCtl(hAsm, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, 740, 480, 70, 26, ID_ACLOSE);
    asmOrigAddr = -1; asmOrigLen = 0; asmUndo.clear();
    SetWindowTextW(hAsmCode, L"; Type 6502 code here, one instruction per line (Syntax help lists what is understood).\r\n; \"Load code from game\" fills this box with the disassembly at the start address.\r\n");
    RECT cr; GetClientRect(hAsm, &cr); asmLayout(cr.right, cr.bottom); asmReassemble(); ShowWindow(hAsm, SW_SHOW); SetFocus(hAsmCode);
}
// a different game was loaded: patches of the old one cannot be undone any more and the "original code" is gone
static void asmRomChanged() { asmUndo.clear(); asmOrigAddr = -1; asmOrigLen = 0; if (hAsm) { wchar_t pcs[8]; _snwprintf(pcs, 8, L"%04X", nes::cpuRegs().pc & 0xffff); SetWindowTextW(hAsmAddr, pcs); asmReassemble(); } }

void romChanged() { chtLoad(); chtFill(); tileRomChanged(); asmRomChanged(); }

// ---- video settings --------------------------------------------------------------------------------------------
namespace {
HWND hVid = nullptr; struct Slider { const wchar_t* label; int* v; int lo, hi; HWND tb, val; };
std::vector<Slider> sliders; int tintV, hueV; HWND hPat, hD3; uint32_t* inkPtr[6]; const wchar_t* inkNames[6] = {L"Paper", L"Ink", L"Red", L"Blue", L"Green", L"Yellow"}; 
void showVals() { for (auto& s : sliders) { wchar_t b[16]; _snwprintf(b, 16, L"%d", *s.v); SetWindowTextW(s.val, b); } }
void vidChanged(bool pal) { FN.clean(); cfg.set("fn_bri", FN.bri); cfg.set("fn_con", FN.con); cfg.set("fn_col", FN.col); cfg.set("fn_hue", FN.hue); cfg.set("fn_str", FN.str); cfg.set("fn_pat", FN.pat); cfg.set("fn_d3", FN.d3 ? 1 : 0); cfg.set("pal_tint", tintV); cfg.set("pal_hue", hueV); if (pal) applyPalette(); else repaintNow(); }
LRESULT CALLBACK vidProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_HSCROLL: { for (auto& s : sliders) if ((HWND)l == s.tb) { *s.v = (int)SendMessageW(s.tb, TBM_GETPOS, 0, 0); showVals(); bool pal = (s.v == &tintV || s.v == &hueV); vidChanged(pal); } return 0; }
        case WM_COMMAND: {
            int id = LOWORD(w);
            if (id == 60 && HIWORD(w) == CBN_SELCHANGE) { FN.pat = (int)SendMessageW(hPat, CB_GETCURSEL, 0, 0); vidChanged(false); return 0; }
            if (id == 61) { FN.d3 = SendMessageW(hD3, BM_GETCHECK, 0, 0) == BST_CHECKED; vidChanged(false); return 0; }
            if (id >= 70 && id < 76) { static COLORREF custom[16]; uint32_t* p = inkPtr[id - 70]; CHOOSECOLORW cc = {sizeof cc}; cc.hwndOwner = h; cc.rgbResult = RGB(*p >> 16 & 255, *p >> 8 & 255, *p & 255); cc.lpCustColors = custom; cc.Flags = CC_RGBINIT | CC_FULLOPEN; if (ChooseColorW(&cc)) { *p = GetRValue(cc.rgbResult) << 16 | GetGValue(cc.rgbResult) << 8 | GetBValue(cc.rgbResult); static const char* ks[6] = {"fn_paper", "fn_k", "fn_r", "fn_b", "fn_g", "fn_y"}; cfg.set(ks[id - 70], (int)*p); vidChanged(false); } return 0; }
            if (id == 80) { FlipSettings d; FN = d; tintV = 56; hueV = 72; for (auto& s : sliders) SendMessageW(s.tb, TBM_SETPOS, TRUE, *s.v); SendMessageW(hPat, CB_SETCURSEL, FN.pat, 0); SendMessageW(hD3, BM_SETCHECK, FN.d3, 0); static const char* ks[6] = {"fn_paper", "fn_k", "fn_r", "fn_b", "fn_g", "fn_y"}; uint32_t* v[6] = {&FN.paper, &FN.k, &FN.r, &FN.b, &FN.g, &FN.y}; for (int i = 0; i < 6; i++) cfg.set(ks[i], (int)*v[i]); showVals(); vidChanged(true); return 0; }
            if (id == 81) { DestroyWindow(h); return 0; }
            break;
        }
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: hVid = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}
void showVideoSettings(HWND owner) {
    if (hVid) { SetForegroundWindow(hVid); return; }
    tintV = cfg.geti("pal_tint", 56); hueV = cfg.geti("pal_hue", 72); regClass(L"FlipNESVideo", vidProc); RECT r = {0, 0, 470, 430}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX; AdjustWindowRect(&r, st, FALSE);
    hVid = CreateWindowExW(0, L"FlipNESVideo", L"Palette and Flipnote filter settings", st | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, owner, nullptr, hInst, nullptr);
    sliders = {{L"Generated NTSC palette: tint", &tintV, 0, 128}, {L"Generated NTSC palette: hue", &hueV, 0, 128}, {L"Flipnote: brightness", &FN.bri, -100, 100}, {L"Flipnote: contrast", &FN.con, -100, 100}, {L"Flipnote: colour threshold", &FN.col, 0, 160}, {L"Flipnote: hue shift", &FN.hue, -180, 180}, {L"Flipnote: dither strength", &FN.str, 0, 100}};
    int y = 10; makeCtl(hVid, L"STATIC", L"The tint and hue only change the palette called \"NTSC (generated)\".", 0, 10, y, 450, 16, 0); y += 22;
    for (auto& s : sliders) { makeCtl(hVid, L"STATIC", s.label, 0, 10, y + 4, 190, 16, 0); s.tb = makeCtl(hVid, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 200, y, 200, 26, 0); SendMessageW(s.tb, TBM_SETRANGE, TRUE, MAKELPARAM(s.lo, s.hi)); SendMessageW(s.tb, TBM_SETPOS, TRUE, *s.v); s.val = makeCtl(hVid, L"STATIC", L"", 0, 410, y + 4, 50, 16, 0); y += 30; }
    showVals(); makeCtl(hVid, L"STATIC", L"Flipnote: dither pattern", 0, 10, y + 4, 190, 16, 0); hPat = makeCtl(hVid, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 200, y, 200, 120, 60);
    for (const wchar_t* t : {L"Bayer 2x2", L"Bayer 4x4 (original)", L"Bayer 8x8", L"Checkerboard"}) SendMessageW(hPat, CB_ADDSTRING, 0, (LPARAM)t); SendMessageW(hPat, CB_SETCURSEL, FN.pat, 0); y += 32;
    hD3 = makeCtl(hVid, L"BUTTON", L"Flipnote 3D: dither the picture too", BS_AUTOCHECKBOX | WS_TABSTOP, 10, y, 300, 20, 61); SendMessageW(hD3, BM_SETCHECK, FN.d3, 0); y += 30;
    uint32_t* pp[6] = {&FN.paper, &FN.k, &FN.r, &FN.b, &FN.g, &FN.y}; for (int i = 0; i < 6; i++) inkPtr[i] = pp[i];
    makeCtl(hVid, L"STATIC", L"Flipnote colours (click to change):", 0, 10, y + 4, 190, 16, 0); for (int i = 0; i < 6; i++) makeCtl(hVid, L"BUTTON", inkNames[i], BS_PUSHBUTTON | WS_TABSTOP, 10 + i * 74, y + 26, 70, 24, 70 + i); y += 62;
    makeCtl(hVid, L"BUTTON", L"Reset all", BS_PUSHBUTTON | WS_TABSTOP, 300, y, 80, 26, 80); makeCtl(hVid, L"BUTTON", L"Close", BS_DEFPUSHBUTTON | WS_TABSTOP, 388, y, 70, 26, 81);
}

void tick() {}
void closeAll() { for (HWND* h : {&hHex, &hPpu, &hTile, &hCht, &hVid, &hAsm}) if (*h) DestroyWindow(*h); }
}
