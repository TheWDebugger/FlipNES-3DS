#include "input.h"
#include <commctrl.h>
#include <cstdio>
#include <vector>

namespace input {
const wchar_t* BUTTON_NAMES[8] = {L"A", L"B", L"Select", L"Start", L"Up", L"Down", L"Left", L"Right"};
Binding bind[2][8];
bool allowOpposites = false;
// gamepad codes: XInput button bits, plus pseudo bits for the left stick and the triggers
enum : uint32_t { PAD_STICK_UP = 0x10000, PAD_STICK_DOWN = 0x20000, PAD_STICK_LEFT = 0x40000, PAD_STICK_RIGHT = 0x80000, PAD_LT = 0x100000, PAD_RT = 0x200000 };
struct XState { DWORD pkt; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
typedef DWORD(WINAPI* XGet)(DWORD, XState*);
static XGet xget = nullptr; static uint32_t padRaw[2]; static bool padInit = false;

void defaults() {
    static const int k1[8][2] = {{'X', 0}, {'Z', 0}, {VK_LSHIFT, VK_RSHIFT}, {VK_RETURN, 0}, {VK_UP, 0}, {VK_DOWN, 0}, {VK_LEFT, 0}, {VK_RIGHT, 0}};
    static const int k2[8][2] = {{'G', 0}, {'F', 0}, {'Y', 0}, {'T', 0}, {'W', 0}, {'S', 0}, {'A', 0}, {'D', 0}};
    static const uint32_t pd[8][2] = {{0x2000, 0x8000}, {0x1000, 0x4000}, {0x0020, 0}, {0x0010, 0}, {0x0001, PAD_STICK_UP}, {0x0002, PAD_STICK_DOWN}, {0x0004, PAD_STICK_LEFT}, {0x0008, PAD_STICK_RIGHT}};
    for (int i = 0; i < 8; i++) for (int j = 0; j < 2; j++) { bind[0][i].key[j] = k1[i][j]; bind[1][i].key[j] = k2[i][j]; bind[0][i].pad[j] = pd[i][j]; bind[1][i].pad[j] = pd[i][j]; }
}
void init() {
    defaults();
    if (padInit) return; padInit = true;
    for (const wchar_t* n : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) { HMODULE m = LoadLibraryW(n); if (m) { xget = (XGet)GetProcAddress(m, "XInputGetState"); if (xget) break; } }
}
void load(const Ini& ini) {
    allowOpposites = ini.geti("allow_opposite_dpad", 0) != 0;
    for (int p = 0; p < 2; p++) for (int i = 0; i < 8; i++) for (int j = 0; j < 2; j++) {
        char k[32]; snprintf(k, sizeof k, "key%d_%d_%d", p, i, j); bind[p][i].key[j] = ini.geti(k, bind[p][i].key[j]);
        snprintf(k, sizeof k, "pad%d_%d_%d", p, i, j); bind[p][i].pad[j] = (uint32_t)ini.geti(k, (int)bind[p][i].pad[j]);
    }
    if (bind[1][2].key[0] == 'R') bind[1][2].key[0] = 'Y';   // R is the rewind key now, so player 2's old default for Select moved to Y
}

void save(Ini& ini) {
    ini.set("allow_opposite_dpad", allowOpposites ? 1 : 0);
    for (int p = 0; p < 2; p++) for (int i = 0; i < 8; i++) for (int j = 0; j < 2; j++) {
        char k[32]; snprintf(k, sizeof k, "key%d_%d_%d", p, i, j); ini.set(k, bind[p][i].key[j]);
        snprintf(k, sizeof k, "pad%d_%d_%d", p, i, j); ini.set(k, (int)bind[p][i].pad[j]);
    }
}
// reads every connected controller once; the first one is player 1, the second player 2
static void pollPads() {
    padRaw[0] = padRaw[1] = 0; if (!xget) return; int n = 0;
    static DWORD retryAt[4];   // asking XInput about an empty slot is slow, so an empty slot is only asked again once a second
    for (DWORD slot = 0; slot < 4 && n < 2; slot++) {
        DWORD tick = GetTickCount(); if (retryAt[slot] && (LONG)(tick - retryAt[slot]) < 0) continue;
        XState s; ZeroMemory(&s, sizeof s); if (xget(slot, &s) != ERROR_SUCCESS) { retryAt[slot] = (tick + 1000) | 1; continue; } retryAt[slot] = 0;
        uint32_t m = s.buttons; const int dz = 16000;
        if (s.ly > dz) m |= PAD_STICK_UP; if (s.ly < -dz) m |= PAD_STICK_DOWN; if (s.lx < -dz) m |= PAD_STICK_LEFT; if (s.lx > dz) m |= PAD_STICK_RIGHT;
        if (s.lt > 128) m |= PAD_LT; if (s.rt > 128) m |= PAD_RT; padRaw[n++] = m;
    }
}
int poll(int player, bool kb) {
    if (player == 0) pollPads(); int m = 0;
    for (int i = 0; i < 8; i++) {
        const Binding& b = bind[player][i]; bool on = false;
        for (int j = 0; j < 2; j++) { if (kb && b.key[j] && (GetAsyncKeyState(b.key[j]) & 0x8000)) on = true; if (b.pad[j] && (padRaw[player] & b.pad[j]) == b.pad[j]) on = true; }
        if (on) m |= 1 << i;
    }
    // opposite directions never reach the console together on a real pad (unless the user turns that off)
    if (!allowOpposites) { if ((m & 0x30) == 0x30) m &= ~0x30; if ((m & 0xc0) == 0xc0) m &= ~0xc0; }
    return m;
}
std::wstring keyName(int vk) {
    if (!vk) return L"-"; switch (vk) { case VK_LSHIFT: return L"Left Shift"; case VK_RSHIFT: return L"Right Shift"; case VK_LCONTROL: return L"Left Ctrl"; case VK_RCONTROL: return L"Right Ctrl"; case VK_LMENU: return L"Left Alt"; case VK_RMENU: return L"Right Alt"; }
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC); bool ext = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE || vk == VK_DIVIDE || vk == VK_NUMLOCK;
    wchar_t b[64] = {}; if (GetKeyNameTextW((LONG)(sc << 16 | (ext ? 1 << 24 : 0)), b, 64) > 0) return b; _snwprintf(b, 64, L"Key %d", vk); return b;
}
std::wstring padName(uint32_t c) {
    if (!c) return L"-";
    switch (c) { case 0x1: return L"D-pad Up"; case 0x2: return L"D-pad Down"; case 0x4: return L"D-pad Left"; case 0x8: return L"D-pad Right"; case 0x10: return L"Start"; case 0x20: return L"Back"; case 0x40: return L"L3"; case 0x80: return L"R3"; case 0x100: return L"LB"; case 0x200: return L"RB"; case 0x1000: return L"A"; case 0x2000: return L"B"; case 0x4000: return L"X"; case 0x8000: return L"Y";
        case PAD_STICK_UP: return L"Stick Up"; case PAD_STICK_DOWN: return L"Stick Down"; case PAD_STICK_LEFT: return L"Stick Left"; case PAD_STICK_RIGHT: return L"Stick Right"; case PAD_LT: return L"LT"; case PAD_RT: return L"RT"; }
    wchar_t b[32]; _snwprintf(b, 32, L"Pad 0x%X", c); return b;
}

// ---- configuration window --------------------------------------------------------------------------------
namespace {
HWND hDlg = nullptr, hCombo = nullptr, hHelp = nullptr; HWND cell[8][4]; int curPlayer = 0, capRow = -1, capCol = -1; bool heldAtStart[256]; uint32_t padAtStart = 0;
enum { ID_CELL = 3000, ID_PLAYER = 3100, ID_DEFAULTS = 3101, ID_CLOSE = 3102, ID_CAPTIMER = 1 };
void refresh() {
    for (int i = 0; i < 8; i++) for (int c = 0; c < 4; c++) { const Binding& b = bind[curPlayer][i]; std::wstring t = c < 2 ? keyName(b.key[c]) : padName(b.pad[c - 2]); if (capRow == i && capCol == c) t = L"press a key..."; SetWindowTextW(cell[i][c], t.c_str()); }
}
void endCapture(const wchar_t* msg) { capRow = capCol = -1; KillTimer(hDlg, ID_CAPTIMER); SetWindowTextW(hHelp, msg); refresh(); }
void startCapture(int r, int c) {
    capRow = r; capCol = c; for (int k = 0; k < 256; k++) heldAtStart[k] = (GetAsyncKeyState(k) & 0x8000) != 0;
    poll(0, false); padAtStart = padRaw[curPlayer]; refresh();
    std::wstring m = std::wstring(L"Press the ") + (c < 2 ? L"key" : L"gamepad button") + L" for " + BUTTON_NAMES[r] + L". Esc cancels, Backspace clears."; SetWindowTextW(hHelp, m.c_str()); SetTimer(hDlg, ID_CAPTIMER, 25, nullptr); SetFocus(hDlg);
}
void capTick() {
    if (capRow < 0) return; Binding& b = bind[curPlayer][capRow];
    if (capCol < 2) {
        if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) && !heldAtStart[VK_ESCAPE]) { endCapture(L"Cancelled."); return; }
        if ((GetAsyncKeyState(VK_BACK) & 0x8000) && !heldAtStart[VK_BACK]) { b.key[capCol] = 0; endCapture(L"Cleared."); return; }
        for (int vk = 8; vk < 255; vk++) {
            if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_ESCAPE || vk == VK_BACK) continue;
            bool down = (GetAsyncKeyState(vk) & 0x8000) != 0; if (!down) heldAtStart[vk] = false; else if (!heldAtStart[vk]) {
                for (int p = 0; p < 2; p++) for (int i = 0; i < 8; i++) for (int j = 0; j < 2; j++) if (p == curPlayer && bind[p][i].key[j] == vk && !(p == curPlayer && i == capRow && j == capCol)) bind[p][i].key[j] = 0;   // a key lives on one button only
                b.key[capCol] = vk; endCapture(L"Bound."); return;
            }
        }
    } else {
        if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) && !heldAtStart[VK_ESCAPE]) { endCapture(L"Cancelled."); return; }
        if ((GetAsyncKeyState(VK_BACK) & 0x8000) && !heldAtStart[VK_BACK]) { b.pad[capCol - 2] = 0; endCapture(L"Cleared."); return; }
        poll(0, false); uint32_t now = padRaw[curPlayer], fresh = now & ~padAtStart; padAtStart = now & padAtStart;
        if (fresh) { for (uint32_t bit = 1; bit; bit <<= 1) if (fresh & bit) { b.pad[capCol - 2] = bit; endCapture(L"Bound."); return; } }
    }
}
LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_COMMAND: {
            int id = LOWORD(w);
            if (id >= ID_CELL && id < ID_CELL + 32 && HIWORD(w) == BN_CLICKED) { int i = id - ID_CELL; startCapture(i / 4, i % 4); return 0; }
            if (id == ID_PLAYER && HIWORD(w) == CBN_SELCHANGE) { curPlayer = (int)SendMessageW(hCombo, CB_GETCURSEL, 0, 0); if (capRow >= 0) endCapture(L""); refresh(); return 0; }
            if (id == ID_DEFAULTS) { defaults(); refresh(); SetWindowTextW(hHelp, L"Defaults restored."); return 0; }
            if (id == ID_CLOSE) { DestroyWindow(h); return 0; }
            break;
        }
        case WM_TIMER: if (w == ID_CAPTIMER) capTick(); return 0;
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: if (capRow >= 0) KillTimer(h, ID_CAPTIMER); capRow = capCol = -1; hDlg = nullptr; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}
void showConfig(HWND owner) {
    if (hDlg) { SetForegroundWindow(hDlg); return; }
    static bool reg = false; if (!reg) { WNDCLASSW wc = {}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"FlipNESControls"; RegisterClassW(&wc); reg = true; }
    RECT r = {0, 0, 560, 380}; DWORD st = WS_CAPTION | WS_SYSMENU | WS_VISIBLE; AdjustWindowRect(&r, st, FALSE);
    hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"FlipNESControls", L"Controller configuration", st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT); auto mk = [&](const wchar_t* cls, const wchar_t* t, DWORD s, int x, int y, int w, int h, int id) { HWND c = CreateWindowExW(0, cls, t, WS_CHILD | WS_VISIBLE | s, x, y, w, h, hDlg, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr); SendMessageW(c, WM_SETFONT, (WPARAM)f, TRUE); return c; };
    mk(L"STATIC", L"Player:", 0, 16, 18, 50, 18, 0); hCombo = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 70, 14, 120, 120, ID_PLAYER); SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)L"Player 1"); SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)L"Player 2"); SendMessageW(hCombo, CB_SETCURSEL, 0, 0); curPlayer = 0;
    const wchar_t* heads[4] = {L"Keyboard 1", L"Keyboard 2", L"Gamepad 1", L"Gamepad 2"}; for (int c = 0; c < 4; c++) mk(L"STATIC", heads[c], SS_CENTER, 90 + c * 115, 52, 110, 18, 0);
    for (int i = 0; i < 8; i++) { mk(L"STATIC", BUTTON_NAMES[i], 0, 20, 78 + i * 30 + 4, 64, 18, 0); for (int c = 0; c < 4; c++) cell[i][c] = mk(L"BUTTON", L"", BS_PUSHBUTTON, 90 + c * 115, 78 + i * 30, 110, 26, ID_CELL + i * 4 + c); }
    hHelp = mk(L"STATIC", L"Click a box, then press the key or gamepad button to use. Controllers: the first one connected is player 1.", 0, 16, 328, 380, 36, 0);
    mk(L"BUTTON", L"Defaults", BS_PUSHBUTTON, 410, 332, 66, 26, ID_DEFAULTS); mk(L"BUTTON", L"Close", BS_DEFPUSHBUTTON, 484, 332, 60, 26, ID_CLOSE);
    refresh();
}
}
