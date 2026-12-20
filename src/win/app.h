// Shared declarations between main.cpp and the tool windows.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "../nes.h"
#include "util.h"

extern HWND hMain;
extern HINSTANCE hInst;
extern Ini cfg;
extern std::wstring dataDir;
void setStatus(const std::wstring& s);
void repaintNow();                 // re-run the filters on the current picture and redraw
void applyPalette();               // after the palette settings changed
std::wstring currentRomPath();

std::string currentPaletteId();    // id of the palette selected in the View menu ("custom" after loading a .pal)

namespace tools {
struct AnimPrefill { std::wstring gif, nsf, wav; };
bool convertAnimation(HWND owner, const AnimPrefill& pf, std::wstring& outPath);       // GIF (+ NSF / .wav) -> .nesanim dialog; true = open the result now
void showHex(HWND owner);
void showPpu(HWND owner);
void showTiles(HWND owner);
void showAssembler(HWND owner);    // Tools > Assembler: 6502 assembler (Mesen syntax) that patches the running game
void showCheats(HWND owner);
void showVideoSettings(HWND owner);
bool prepareWavFile(HWND owner, const std::wstring& wavPath, std::wstring& outPath);   // fix a recording / build a tape from a sound; true = convert the prepared .wav now
bool convertWavFile(HWND owner, const std::wstring& wavPath, std::wstring& outPath);   // Study Box recording -> .studybox; true = open the result now
void romChanged();                 // load the cheat list of the new game
void tick();                       // once per emulated frame
void closeAll();
bool promptNumber(HWND owner, const wchar_t* title, const wchar_t* label, double& v);
HWND makeCtl(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id);
}
