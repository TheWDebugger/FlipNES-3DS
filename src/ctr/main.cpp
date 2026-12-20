// FlipNES for the Nintendo 3DS (.3dsx homebrew).
//
// The emulation core (src/nes_core.cpp and the .inl files) is the same code the Windows build uses and is not changed.
// This file is the 3DS front end: the picture goes to the top screen, the bottom screen shows a text menu and a file
// browser, sound goes through the DSP (ndsp), and the buttons are read from the HID service.
//
// Controls while playing:  D-pad / Circle Pad = D-pad, A / B / Start / Select = the same NES buttons
//                          X (hold) = fast forward, L = quick save, R = quick load, tap the bottom screen = menu
#include <3ds.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "../nes.h"
#include "audio.h"
#include "video.h"

// The core keeps some large objects on the stack; the default 32 KB is too small for comfort.
extern "C" { u32 __stacksize__ = 256 * 1024; }

static const char* BASE = "sdmc:/3ds/flipnes";

// ---- settings --------------------------------------------------------------------------------------------------
struct Config {
    int size = ctrvideo::SZ_NATIVE, overscan = 0, vol = 100, region = 0, sound = 1, slot = 0;
    std::string pal = "hw", dir = std::string(BASE) + "/roms";
};
static Config cfg;

static std::string cfgPath() { return std::string(BASE) + "/config.ini"; }

static void loadConfig() {
    FILE* f = fopen(cfgPath().c_str(), "r"); if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char* eq = strchr(line, '='); if (!eq) continue;
        *eq = 0; std::string k = line, v = eq + 1;
        while (!v.empty() && (v.back() == '\n' || v.back() == '\r')) v.pop_back();
        int n = atoi(v.c_str());
        if (k == "size") cfg.size = std::clamp(n, 0, ctrvideo::SZ_COUNT - 1);
        else if (k == "overscan") cfg.overscan = n ? 1 : 0;
        else if (k == "vol") cfg.vol = std::clamp(n, 0, 100);
        else if (k == "region") cfg.region = n ? 1 : 0;
        else if (k == "sound") cfg.sound = n ? 1 : 0;
        else if (k == "slot") cfg.slot = std::clamp(n, 0, 3);
        else if (k == "pal" && !v.empty()) cfg.pal = v;
        else if (k == "dir" && !v.empty()) cfg.dir = v;
    }
    fclose(f);
}

static void saveConfig() {
    FILE* f = fopen(cfgPath().c_str(), "w"); if (!f) return;
    fprintf(f, "size=%d\noverscan=%d\nvol=%d\nregion=%d\nsound=%d\nslot=%d\npal=%s\ndir=%s\n", cfg.size, cfg.overscan, cfg.vol, cfg.region, cfg.sound, cfg.slot, cfg.pal.c_str(), cfg.dir.c_str());
    fclose(f);
}

// ---- files -----------------------------------------------------------------------------------------------------
static void ensureDirs() {
    mkdir("sdmc:/3ds", 0777); mkdir(BASE, 0777);
    for (const char* sub : {"/roms", "/saves", "/states"}) mkdir((std::string(BASE) + sub).c_str(), 0777);
}

static bool readFile(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return false; }
    out.resize((size_t)n);
    bool ok = n == 0 || fread(out.data(), 1, (size_t)n, f) == (size_t)n;
    fclose(f); return ok;
}

static bool writeFile(const std::string& path, const uint8_t* d, size_t n) {
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return false;
    bool ok = n == 0 || fwrite(d, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

static std::string lowerStr(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static std::string extOf(const std::string& n) { size_t p = n.find_last_of('.'); return p == std::string::npos ? "" : lowerStr(n.substr(p)); }
static std::string baseOf(const std::string& p) { size_t s = p.find_last_of("/"); return s == std::string::npos ? p : p.substr(s + 1); }

// ---- state of the running game ---------------------------------------------------------------------------------
static std::string gameFile, gameBase;     // file name, and a file-system safe name without extension
static bool batteryDirty = false;
static std::string lastMsg;
static bool statusDirty = true;

static std::string savPath() { return std::string(BASE) + "/saves/" + gameBase + "-" + nes::romId + ".sav"; }
static std::string statePath(int slot) { return std::string(BASE) + "/states/" + gameBase + "-" + nes::romId + "_" + std::to_string(slot) + ".fns"; }

static void saveBattery() {
    if (!nes::running || !nes::hasBattery || nes::sram.empty()) return;
    writeFile(savPath(), nes::sram.data(), nes::sram.size()); batteryDirty = false;
}
static void loadBattery() {
    if (!nes::hasBattery) return;
    std::vector<uint8_t> d;
    if (readFile(savPath(), d) && d.size() == nes::sram.size()) std::copy(d.begin(), d.end(), nes::sram.begin());
}

static void setMsg(const std::string& s) { lastMsg = s; statusDirty = true; }

// ---- screens ---------------------------------------------------------------------------------------------------
// Top screen: double buffered, and every swap is preceded by a fresh blit of the current picture.
// Bottom screen: a libctru text console on a single buffer (so text never flickers between two stale copies).
static void present() {
    u16 w, h;
    u8* fbp = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (fbp && w == ctrvideo::SCR_H) ctrvideo::blit(nes::fb, (uint16_t*)fbp, cfg.size, cfg.overscan != 0);
    gfxFlushBuffers(); gfxSwapBuffers();
}

static void at(int row, int col) { printf("\x1b[%d;%dH", row, col); }

// ---- input -----------------------------------------------------------------------------------------------------
static u32 gHeld = 0, gPressed = 0, gRepeat = 0;
static int repCnt[32];

static void pollPad() {
    u32 prev = gHeld;
    hidScanInput(); gHeld = hidKeysHeld(); gPressed = gHeld & ~prev; gRepeat = gPressed;
    for (int b = 0; b < 32; b++) {
        if (!(gHeld >> b & 1)) { repCnt[b] = 0; continue; }
        if (gPressed >> b & 1) { repCnt[b] = 0; continue; }
        if (++repCnt[b] >= 20 && (repCnt[b] - 20) % 4 == 0) gRepeat |= 1u << b;      // key repeat for menus
    }
}

// NES button bits: A=1 B=2 Select=4 Start=8 Up=16 Down=32 Left=64 Right=128
static int nesButtons(u32 held) {
    int b = 0;
    if (held & KEY_A) b |= 1;
    if (held & KEY_B) b |= 2;
    if (held & KEY_SELECT) b |= 4;
    if (held & KEY_START) b |= 8;
    if (held & KEY_DUP) b |= 16;
    if (held & KEY_DDOWN) b |= 32;
    if (held & KEY_DLEFT) b |= 64;
    if (held & KEY_DRIGHT) b |= 128;
    circlePosition cp; hidCircleRead(&cp);
    if (cp.dy > 40) b |= 16; else if (cp.dy < -40) b |= 32;
    if (cp.dx < -40) b |= 64; else if (cp.dx > 40) b |= 128;
    if ((b & 0xc0) == 0xc0) b &= ~0xc0;        // Left+Right together glitch many games
    if ((b & 0x30) == 0x30) b &= ~0x30;
    return b;
}

// Called by the core whenever the game reads the controllers, so the game sees the newest button state.
static void liveInput() { hidScanInput(); nes::keys = nesButtons(hidKeysHeld()); nes::keys2 = 0; }

// ---- loading a game --------------------------------------------------------------------------------------------
static void loadBios() {
    std::vector<uint8_t> d; std::string info;
    if (readFile(std::string(BASE) + "/disksys.rom", d) && nes::isFdsBios(d.data(), d.size())) nes::fdsSetBios(d.data(), d.size(), true, info);
    d.clear();
    if (readFile(std::string(BASE) + "/StudyBox.bin", d) && nes::isStudyBoxBios(d.data(), d.size())) nes::sbSetBios(d.data(), d.size(), info);
}

static void applyPalette() {
    nes::palPresetApply(cfg.pal.c_str(), 56, 72);
    nes::repaintFromIndices();
}

static void resetAudioRate() { ctraudio::clear(); nes::setOutputRate(ctraudio::RATE); }

// Returns an empty string on success, otherwise the reason.
static std::string loadGame(const std::string& path) {
    std::vector<uint8_t> d;
    if (!readFile(path, d)) return "Could not read the file.";
    std::string name = baseOf(path);

    // A BIOS file is not a game: remember it for later and carry on.
    if (nes::isFdsBios(d.data(), d.size())) {
        std::string info; nes::fdsSetBios(d.data(), d.size(), true, info);
        writeFile(std::string(BASE) + "/disksys.rom", d.data(), d.size());
        return "FDS BIOS installed. Now load a .fds disk.";
    }
    if (nes::isStudyBoxBios(d.data(), d.size())) {
        std::string info; nes::sbSetBios(d.data(), d.size(), info);
        writeFile(std::string(BASE) + "/StudyBox.bin", d.data(), d.size());
        return "Study Box BIOS installed. Now load a .studybox tape.";
    }
    if (nes::isFdsDisk(d.data(), d.size()) && !nes::fdsHasBios()) return "FDS disks need disksys.rom in sdmc:/3ds/flipnes/ (or load it from this browser).";
    if (nes::isStudyBoxTape(d.data(), d.size()) && !nes::sbHasBios()) return "Study Box tapes need StudyBox.bin in sdmc:/3ds/flipnes/.";

    saveBattery();
    std::string err;
    nes::setRegion(cfg.region);
    nes::vsNameHint(name);
    if (!nes::loadRom(d.data(), d.size(), err)) return err.empty() ? "The file could not be loaded." : err;

    gameFile = name;
    gameBase = name.substr(0, name.find_last_of('.'));
    for (auto& c : gameBase) if (!isalnum((unsigned char)c) && c != '-' && c != '_') c = '_';
    loadBattery();
    applyPalette();
    resetAudioRate();
    nes::ffw = false;
    return "";
}

// ---- file browser ----------------------------------------------------------------------------------------------
struct Entry { std::string name; bool dir; };

static bool isGameExt(const std::string& e) {
    return e == ".nes" || e == ".unf" || e == ".unif" || e == ".fds" || e == ".nesanim" || e == ".studybox" || e == ".rom" || e == ".bin";
}

static std::vector<Entry> listDir(const std::string& dir, bool& ok) {
    std::vector<Entry> v; DIR* d = opendir(dir.c_str()); ok = d != nullptr; if (!d) return v;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name; if (n == "." || n == ".." || n.empty()) continue;
        // Only d_name is relied on (not every newlib fills d_type): a game extension means a file, anything else is checked with stat().
        bool isDir = false;
        if (!isGameExt(extOf(n))) { struct stat st; if (stat((dir + (dir.back() == '/' ? "" : "/") + n).c_str(), &st) == 0) isDir = S_ISDIR(st.st_mode); }
        if (isDir || isGameExt(extOf(n))) v.push_back({n, isDir});
    }
    closedir(d);
    std::sort(v.begin(), v.end(), [](const Entry& a, const Entry& b) { return a.dir != b.dir ? a.dir : lowerStr(a.name) < lowerStr(b.name); });
    return v;
}

static std::string joinPath(const std::string& dir, const std::string& n) { return dir + (dir.back() == '/' ? "" : "/") + n; }

static std::string parentOf(const std::string& dir) {
    std::string d = dir; while (d.size() > 6 && d.back() == '/') d.pop_back();      // keep "sdmc:/"
    size_t p = d.find_last_of('/');
    return p == std::string::npos || p < 6 ? "sdmc:/" : d.substr(0, p);
}

// true = a game was picked (path filled in); false = cancelled or the app is closing
static bool browse(std::string& picked) {
    std::string dir = cfg.dir; bool ok;
    std::vector<Entry> list = listDir(dir, ok);
    if (!ok) { dir = "sdmc:/"; list = listDir(dir, ok); }
    int sel = 0, top = 0; bool dirty = true; const int rows = 25;
    while (aptMainLoop()) {
        pollPad();
        int n = (int)list.size();
        if (gRepeat & KEY_DDOWN) { if (n) sel = (sel + 1) % n; dirty = true; }
        if (gRepeat & KEY_DUP) { if (n) sel = (sel + n - 1) % n; dirty = true; }
        if (gRepeat & KEY_DRIGHT) { if (n) sel = std::min(n - 1, sel + rows); dirty = true; }
        if (gRepeat & KEY_DLEFT) { sel = std::max(0, sel - rows); dirty = true; }
        if (gPressed & KEY_B) {
            if (dir == "sdmc:/") return false;
            std::string child = baseOf(dir); dir = parentOf(dir); list = listDir(dir, ok); sel = 0;
            for (int i = 0; i < (int)list.size(); i++) if (list[i].name == child) sel = i;
            dirty = true;
        }
        if ((gPressed & KEY_A) && n) {
            const Entry& e = list[sel];
            if (e.dir) { dir = joinPath(dir, e.name); list = listDir(dir, ok); sel = 0; top = 0; dirty = true; }
            else { cfg.dir = dir; picked = joinPath(dir, e.name); return true; }
        }
        if (gPressed & KEY_START) return false;
        if (dirty) {
            if (sel < top) top = sel;
            if (sel >= top + rows) top = sel - rows + 1;
            consoleClear();
            std::string title = dir.size() > 38 ? "..." + dir.substr(dir.size() - 35) : dir;
            at(1, 1); printf("%s", title.c_str());
            if (list.empty()) { at(3, 2); printf("(no games here)"); }
            for (int i = 0; i < rows && top + i < n; i++) {
                const Entry& e = list[top + i];
                std::string t = e.name + (e.dir ? "/" : ""); if (t.size() > 36) t = t.substr(0, 35) + "~";
                at(2 + i, 1); printf("%c %s", top + i == sel ? '>' : ' ', t.c_str());
            }
            at(29, 1); printf("A open/play  B back  Start cancel");
            present(); dirty = false;
        }
        gspWaitForVBlank();
    }
    return false;
}

// ---- menu ------------------------------------------------------------------------------------------------------
enum { M_RESUME, M_LOAD, M_RESET, M_POWER, M_SAVE, M_LOADST, M_SLOT, M_SIZE, M_OVER, M_PAL, M_REGION, M_SOUND, M_VOL, M_EXIT, M_COUNT };

static std::string palName(const std::string& id) {
    for (size_t i = 0; i < nes::palPresetCount(); i++) { const char *g, *pid, *nm; nes::palPresetInfo(i, &g, &pid, &nm); if (id == pid) return nm; }
    return id;
}
static void cyclePalette(int dir) {
    size_t n = nes::palPresetCount(); if (!n) return;
    int cur = 0;
    for (size_t i = 0; i < n; i++) { const char *g, *pid, *nm; nes::palPresetInfo(i, &g, &pid, &nm); if (cfg.pal == pid) cur = (int)i; }
    cur = (cur + dir + (int)n) % (int)n;
    const char *g, *pid, *nm; nes::palPresetInfo((size_t)cur, &g, &pid, &nm); cfg.pal = pid;
    applyPalette();
}

static void quickSave() {
    if (!nes::running) return;
    std::vector<uint8_t> d = nes::saveState();
    setMsg(writeFile(statePath(cfg.slot), d.data(), d.size()) ? "State saved to slot " + std::to_string(cfg.slot + 1) + "." : "Could not write the state file.");
}
static void quickLoad() {
    if (!nes::running) return;
    std::vector<uint8_t> d; std::string e;
    if (!readFile(statePath(cfg.slot), d)) { setMsg("Slot " + std::to_string(cfg.slot + 1) + " is empty."); return; }
    if (nes::loadState(d.data(), d.size(), e)) { ctraudio::clear(); setMsg("State loaded from slot " + std::to_string(cfg.slot + 1) + "."); }
    else setMsg("State not loaded: " + e);
}

// Returns true when the app should exit.
static bool runMenu() {
    ctraudio::clear();
    saveBattery();
    int sel = nes::running ? M_RESUME : M_LOAD; bool dirty = true; std::string note;
    if (!nes::running) note = "Put games in sdmc:/3ds/flipnes/roms";
    while (aptMainLoop()) {
        pollPad();
        int dx = 0; if (gRepeat & KEY_DLEFT) dx = -1; if (gRepeat & KEY_DRIGHT) dx = 1;
        if (gRepeat & KEY_DDOWN) { sel = (sel + 1) % M_COUNT; dirty = true; }
        if (gRepeat & KEY_DUP) { sel = (sel + M_COUNT - 1) % M_COUNT; dirty = true; }
        bool act = (gPressed & KEY_A) != 0;
        if ((gPressed & (KEY_B | KEY_START)) && nes::running) { saveConfig(); return false; }

        if (dx || act) {
            dirty = true; note.clear();
            int step = dx ? dx : 1;
            switch (sel) {
                case M_RESUME: if (act) { if (nes::running) { saveConfig(); return false; } note = "Load a game first."; } break;
                case M_LOAD: if (act) {
                    std::string p; if (browse(p)) { std::string r = loadGame(p); if (r.empty()) { saveConfig(); return false; } note = r; }
                } break;
                case M_RESET: if (act) { if (nes::running) { nes::softReset(); ctraudio::clear(); saveConfig(); return false; } note = "Load a game first."; } break;
                case M_POWER: if (act) { if (nes::running) { saveBattery(); nes::hardReset(); loadBattery(); ctraudio::clear(); saveConfig(); return false; } note = "Load a game first."; } break;
                case M_SAVE: if (act) { if (nes::running) { quickSave(); note = lastMsg; } else note = "Load a game first."; } break;
                case M_LOADST: if (act) { if (nes::running) { quickLoad(); note = lastMsg; } else note = "Load a game first."; } break;
                case M_SLOT: cfg.slot = (cfg.slot + step + 4) % 4; break;
                case M_SIZE: cfg.size = (cfg.size + step + ctrvideo::SZ_COUNT) % ctrvideo::SZ_COUNT; break;
                case M_OVER: cfg.overscan ^= 1; break;
                case M_PAL: cyclePalette(step); break;
                case M_REGION: cfg.region ^= 1; nes::setRegion(cfg.region); resetAudioRate(); break;
                case M_SOUND: cfg.sound ^= 1; ctraudio::clear(); break;
                case M_VOL: if (act && cfg.vol >= 100) cfg.vol = 0; else cfg.vol = std::clamp(cfg.vol + 10 * step, 0, 100); ctraudio::setVolume(cfg.vol / 100.0); break;
                case M_EXIT: if (act) { saveConfig(); return true; } break;
            }
        }
        if (dirty) {
            consoleClear();
            at(1, 1); printf("FlipNES 3DS");
            at(2, 1); printf("%s", nes::running ? gameFile.substr(0, 38).c_str() : "(no game loaded)");
            char v[64];
            const char* names[M_COUNT] = {"Resume", "Load game...", "Reset", "Power cycle", "Save state", "Load state", "State slot", "Screen size", "Overscan", "Palette", "Region", "Sound", "Volume", "Exit to menu"};
            for (int i = 0; i < M_COUNT; i++) {
                v[0] = 0;
                switch (i) {
                    case M_SLOT: snprintf(v, sizeof v, "< %d >", cfg.slot + 1); break;
                    case M_SIZE: snprintf(v, sizeof v, "< %s >", ctrvideo::sizeName(cfg.size)); break;
                    case M_OVER: snprintf(v, sizeof v, "< %s >", cfg.overscan ? "hide 8 lines" : "off"); break;
                    case M_PAL: snprintf(v, sizeof v, "< %.18s >", palName(cfg.pal).c_str()); break;
                    case M_REGION: snprintf(v, sizeof v, "< %s >", cfg.region ? "PAL 50 Hz" : "NTSC 60 Hz"); break;
                    case M_SOUND: snprintf(v, sizeof v, "< %s >", !ctraudio::active() ? "no DSP firmware" : cfg.sound ? "on" : "off"); break;
                    case M_VOL: snprintf(v, sizeof v, "< %d%% >", cfg.vol); break;
                }
                at(4 + i, 1); printf("%c %-14s %s", i == sel ? '>' : ' ', names[i], v);
            }
            if (!note.empty()) { at(20, 1); printf("%.39s", note.c_str()); if (note.size() > 39) { at(21, 1); printf("%.39s", note.c_str() + 39); } }
            at(24, 1); printf("Up/Down: choose   Left/Right: change");
            at(25, 1); printf("A: select   B or Start: back to the game");
            at(27, 1); printf("In game:  X fast forward   L save   R load");
            at(28, 1); printf("          touch the screen = this menu");
            present(); dirty = false;
        }
        gspWaitForVBlank();
    }
    return true;
}

// ---- game screen status ----------------------------------------------------------------------------------------
static void drawStatus(double fps, bool isNew) {
    consoleClear();
    at(1, 1); printf("FlipNES 3DS%s", isNew ? "  (New 3DS speed-up on)" : "");
    at(3, 1); printf("%.38s", gameFile.c_str());
    at(5, 1); printf("Speed: %.1f fps (100%% = %.1f)", fps, 1000.0 / nes::FT);
    if (!lastMsg.empty()) { at(7, 1); printf("%.39s", lastMsg.c_str()); }
    at(26, 1); printf("Touch the screen for the menu");
    at(27, 1); printf("X fast forward   L save   R load");
    at(28, 1); printf("State slot: %d", cfg.slot + 1);
}

// ---- main ------------------------------------------------------------------------------------------------------
int main(int, char**) {
    gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_RGB565_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    consoleInit(GFX_BOTTOM, nullptr);
    osSetSpeedupEnable(true);                  // New 3DS: 804 MHz and the extra cache (no effect on an Old 3DS)
    bool isNew = false; APT_CheckNew3DS(&isNew);

    ensureDirs(); loadConfig();
    if (!ctraudio::start()) setMsg("No DSP firmware: running without sound.");
    ctraudio::setVolume(cfg.vol / 100.0);

    nes::hooks.msg = [](const char* s) { setMsg(s); };
    nes::hooks.audio = [](const float* a, int n) { if (n < 0 || (!nes::ffw && cfg.sound)) ctraudio::push(a, n); };
    nes::hooks.input = liveInput;
    nes::init();
    nes::setRegion(cfg.region);
    nes::setOutputRate(ctraudio::RATE);
    loadBios();
    applyPalette();
    for (int i = 0; i < 256 * 240; i++) nes::fb[i] = 0xff000000u;

    bool quit = false;
    double acc = 0, fps = 0; int fpsFrames = 0; u64 lastTick = svcGetSystemTick(), fpsT0 = lastTick; int statusTimer = 0; u64 lastSave = lastTick;
    auto resync = [&]() { ctraudio::clear(); present(); statusDirty = true; lastTick = svcGetSystemTick(); fpsT0 = lastTick; fpsFrames = 0; acc = 0; };

    while (!quit && aptMainLoop()) {
        if (!nes::running) {                   // nothing loaded yet: the menu is the only thing to do
            quit = runMenu(); if (quit) break;
            if (nes::running) resync();
            continue;
        }

        pollPad();
        if (gPressed & KEY_TOUCH) { quit = runMenu(); resync(); continue; }
        if (gPressed & KEY_L) quickSave();
        if (gPressed & KEY_R) quickLoad();

        bool ff = (gHeld & KEY_X) != 0; nes::ffw = ff;
        u64 now = svcGetSystemTick();
        double dt = (double)(now - lastTick) * 1000.0 / SYSCLOCK_ARM11; lastTick = now;
        if (dt > 100) dt = 100;
        acc += dt;
        int maxRun = ff ? 4 : 2, ran = 0;
        if (ff) acc = nes::FT * maxRun;

        while (acc >= nes::FT && ran < maxRun) {
            if (!ff && ctraudio::active() && cfg.sound) nes::setOutputRate(ctraudio::pacedRate());
            nes::keys = nesButtons(gHeld); nes::keys2 = 0;
            nes::runFrame();
            if (!ff && cfg.sound) ctraudio::flush();
            acc -= nes::FT; ran++; fpsFrames++;
            if (nes::hasBattery) batteryDirty = true;
        }
        if (acc > nes::FT * 2) acc = nes::FT * 2;
        if (ran) present();

        if (now - fpsT0 >= SYSCLOCK_ARM11) {        // once a second
            fps = fpsFrames * (double)SYSCLOCK_ARM11 / (double)(now - fpsT0); fpsFrames = 0; fpsT0 = now; statusDirty = true;
        }
        if (batteryDirty && now - lastSave > 30ull * SYSCLOCK_ARM11) { saveBattery(); lastSave = now; }
        if (statusDirty && ++statusTimer >= 10) { drawStatus(fps, isNew); statusDirty = false; statusTimer = 0; }
        if (!ff) gspWaitForVBlank();
    }

    saveBattery(); saveConfig();
    ctraudio::stop();
    gfxExit();
    return 0;
}
