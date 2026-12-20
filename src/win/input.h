// Keyboard and gamepad input, plus the controller configuration window.
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include "util.h"

namespace input {
// NES button order = bit order: A, B, Select, Start, Up, Down, Left, Right
struct Binding { int key[2]; uint32_t pad[2]; };
extern Binding bind[2][8];
extern bool allowOpposites;                         // let Left+Right / Up+Down reach the console together
void init();
void defaults();
void load(const Ini& ini);
void save(Ini& ini);
int poll(int player, bool keyboardActive);          // NES button bits for a player
std::wstring keyName(int vk);
std::wstring padName(uint32_t code);
void showConfig(HWND owner);
extern const wchar_t* BUTTON_NAMES[8];
}
