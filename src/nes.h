// FlipNES native core: public interface used by the Windows front end and the headless test runner.
// This is a line-by-line C++ port of the emulation core of FlipNES v1.95 (the HTML/JavaScript original).
#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace nes {

struct Hooks {
    void (*msg)(const char*) = nullptr;                  // status text
    void (*audio)(const float*, int) = nullptr;          // a batch of mono samples at the output rate
    void (*midi)(int, int, int) = nullptr;               // MIDI short message (status, data1, data2)
    void (*input)() = nullptr;                           // called when the game reads the controllers: refresh keys / keys2 with the newest button state
};
extern Hooks hooks;

// ---- video ----------------------------------------------------------------------------------------
extern uint32_t fb[256 * 240];       // 0xAABBGGRR, one entry per pixel
extern uint16_t pxi[256 * 240];      // NES palette index (+ emphasis bits 6-8), lets a palette change repaint a paused picture
extern uint32_t PAL[64];             // active 64 colour palette, 0xFFBBGGRR
void repaintFromIndices();           // refill fb from pxi after the palette changed
uint32_t backdropColor();            // colour of the universal backdrop right now (0xFFBBGGRR), the border colour of a real NES picture
int frameParity();                   // 0 / 1, flips every frame: the NTSC colour phase of line 0 alternates, which is what makes dot crawl move
void setPaletteRGB(const uint32_t rgb[64]);   // 0x00RRGGBB entries

// ---- machine state shared with front end ----------------------------------------------------------
extern bool running, paused, ffw;
extern int keys, keys2;              // pad bits: A=1 B=2 Select=4 Start=8 Up=16 Down=32 Left=64 Right=128 (player 1 / 2)
extern int reg;                      // 0 NTSC, 1 PAL
extern double FT;                    // frame time in ms
extern int SL;                       // scanlines per frame
extern double cps;                   // CPU cycles per output sample
extern int mapper;
extern bool chrRam;
extern std::vector<uint8_t> prg, chr, sram;
extern uint8_t ram[2048], vram[2048], pram[32], oam[256];
extern std::string romName, romId;
extern int outMode;                  // 0 APU sound, 1 MIDI device, 2 off, 3 MarioNES MIDI
extern bool crushOn, swOn;
extern int epMode;                   // 0 auto, 1 always, 2 off
extern double epVol;
extern int epOn;
extern int byL8, bySpr;              // "bypass screen limits": show left 8 px / no 8 sprites per line limit
extern bool hasBattery;

// ---- lifecycle ------------------------------------------------------------------------------------
void init();                                           // call once
bool loadRom(const uint8_t* d, size_t n, std::string& err);   // .nes or .fds (an FDS BIOS must be set first)
bool isFdsDisk(const uint8_t* d, size_t n);
bool isFdsBios(const uint8_t* d, size_t n);
void hardReset();
void softReset();
void runFrame();
void setRegion(int r);
void setOutputRate(double hz);                          // audio output sample rate (sets cps)
void audioClear();                                     // tell the sink to drop buffered audio (call when the host clears its buffer)

// ---- palettes -------------------------------------------------------------------------------------------
size_t palPresetCount();
void palPresetInfo(size_t i, const char** group, const char** id, const char** name);
bool palPresetApply(const char* id, int tint, int hue);   // ids: orig, ntsc (uses tint/hue) and the presets above
const unsigned* captureCardPalette();                       // 64 x 0xRRGGBB, the 'capture card' filter's colours
bool palPresetRGB(const char* id, int tint, int hue, uint32_t out[64]);   // the colours of a preset without making it the active palette (0x00RRGGBB); same ids as palPresetApply

// ---- save states ----------------------------------------------------------------------------------
std::vector<uint8_t> saveState();
bool loadState(const uint8_t* d, size_t n, std::string& err);

// ---- cheats ---------------------------------------------------------------------------------------
struct Cheat { std::string text, name; bool on = true; int kind = 0 /*0 gg,1 hex*/; int a = 0, v = 0, c = -1; };
// parses one line ("SXIOPO name" or "075A:09 name"); returns false and fills err on failure
bool cheatParse(const std::string& line, Cheat& out, std::string& err);
void cheatsApply(const std::vector<Cheat>& list);

// ---- FDS ------------------------------------------------------------------------------------------
void fdsSetBios(const uint8_t* d, size_t n, bool patchLook, std::string& info);
// ---- Nintendo Vs. System (UniSystem) ----
bool vsActive();                       // a Vs. ROM is loaded
void vsNameHint(const std::string& fileName);   // call before loadRom: plain iNES files carry no PPU type, so the file name is used as a hint
int vsPpuType();                       // NES 2.0 numbering: 0 = RP2C03/RC2C03, 2..5 = RP2C04-0001..0004, 8..11 = RC2C05-01..04
int vsDetectedPpuType();
void vsSetPpuType(int type);           // -1 = back to the detected type
const char* vsPpuName(int type);
int vsDip();                           // DIP switches, bit 0 = switch 1
void vsSetDip(int bits);
bool vsRegisterSwap();                 // $2000/$2001 swapped like on an RC2C05 board
void vsSetRegisterSwap(bool on);
bool vsSwapPads();                     // player 1 on $4017 (left stick) instead of $4016
void vsSetSwapPads(bool on);
bool vsSwapStartSelect();              // Start acts as the Vs. "1"/"2" buttons (they sit in the pad's Select position)
void vsSetSwapStartSelect(bool on);
void vsInsertCoin(int slot);           // 0 or 1
void vsSetService(bool held);
int vsHardware();                      // NES 2.0 Vs. hardware type (1..4 = protection chip that is not emulated)
std::string vsInfo();                  // one-line description for the status bar
bool fdsHasBios();
int  fdsSideCount();
std::string fdsSideName(int i);
void fdsChangeSide(int side);                          // -1 ejects; takes effect through the drive model after a delay driven by the caller
void fdsInsertNow(int side);
bool fdsInserted();
int  fdsCurrentSide();
std::vector<uint8_t> fdsSaveDisk(bool& lost);
bool fdsIsActive();
extern bool fdsPatchOn;

// ---- Study Box (Fukutake cassette learning system) -------------------------------------------------------
struct StudyBoxStatus { bool active = false, seeking = false, audio = false, found = false; int pages = 0, page = -1; double seconds = 0, totalSeconds = 0; int64_t bytesRead = 0; };
bool isStudyBoxTape(const uint8_t* d, size_t n);       // a .studybox file ("STBX")
bool isStudyBoxBios(const uint8_t* d, size_t n);       // a 262144 byte StudyBox.bin, headerless or with an iNES header
void sbSetBios(const uint8_t* d, size_t n, std::string& info);
bool sbHasBios();
bool sbIsActive();                                     // a Study Box tape is loaded and running
int  sbPageCount();
std::string sbInfo();                                  // one-line description of the loaded tape (page count, audio notes)
StudyBoxStatus sbStatus();
void sbRewindTape();                                   // put the tape back to just before the first page
void sbSeekPage(int page);                             // move the tape to the start of a page (0-based)
void sbSetVolume(double v);                            // tape audio level, 0..1 (default 0.5)

// ---- NES animations (.nesanim: picture frames as NES palette indices + NSF and/or PCM audio, see nesanim.h) --------------------------
struct AnimStatus {
    bool active = false, hasPcm = false, hasNsf = false, hasPalette = false, ended = false;
    int frame = 0, frames = 0, loopMode = 0, loopCount = 0, loopsDone = 0, paletteMatch = 0;
    double seconds = 0, totalSeconds = 0;                // position inside the current loop / length of one loop
    std::string title, paletteId, warning;
};
bool isNesAnim(const uint8_t* d, size_t n);            // a .nesanim file ("NANM"); loadRom() opens it
bool animIsActive();
AnimStatus animStatus();
std::string animInfo();                                // multi-line description of the loaded animation
void animRestart();                                    // back to the first frame; the NSF starts again, the PCM track from its start
void animSetVolume(double v);                          // PCM level, 0..1 (default 0.5)
bool animGetPalette(uint32_t rgb[64]);                 // the palette stored in the file (0x00RRGGBB), if it has one

// ---- cartridge RAM persistence --------------------------------------------------------------------
std::vector<uint8_t> romFileBytes();                   // the iNES image as loaded (for "Save ROM" after hex edits)
std::vector<uint8_t> buildRomWithEdits();              // rebuilds an iNES file from the current PRG/CHR data

// ---- movies (TAS) ---------------------------------------------------------------------------------
struct Movie {
    std::string fmt, rom, note;
    int n = 0; int pal = -1;                           // pal: -1 unknown, 0 NTSC, 1 PAL
    std::vector<uint8_t> cmd, p1, p2;
};
bool movieParseText(const std::string& txt, const std::string& fmt, Movie& m, std::string& err);
bool movieParseBK2(const std::string& log, const std::string& hdr, Movie& m, std::string& err);
bool movieParseRaw(const uint8_t* d, size_t n, bool two, Movie& m, std::string& err);
bool movieStart(const Movie& m, std::string& err);
void movieStop(bool quiet);
bool movieActive();
extern double tasOffset;                               // input offset in frames (fractions allowed)
extern int tasRamMode;                                 // 0 all $00, 1 FCEUX pattern, 2 all $FF
std::string movieStatus();                             // last status line

// ---- debugging helpers ----------------------------------------------------------------------------
int  ppuPeek(int addr);                                // PPU address space read without side effects
void ppuPoke(int addr, int val);
int  cpuPeek(int addr);                                // RAM, cartridge RAM and ROM windows only (no register side effects)
void cpuPoke(int addr, int val);
int  cpuPrgOffset(int addr);                           // PRG ROM offset that a CPU address ($6000-$FFFF) reads from right now, -1 if it is not PRG ROM
int  cpuWriteCode(int addr, int val);                  // patch one byte for the assembler: 0 = not writable, 1 = RAM, 2 = PRG ROM (the image "Save ROM" writes out)
struct CpuRegs { int A, X, Y, sp, pc, p; int64_t cyc; int ctrl, mask, v, t; };
CpuRegs cpuRegs();

// ---- test hooks (headless runner) -----------------------------------------------------------------
double rawPdot();

} // namespace nes
