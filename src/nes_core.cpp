// FlipNES native core. One translation unit: the parts share the original's global state.
#define _USE_MATH_DEFINES
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <map>
#include <regex>
#include <string>
#include <vector>
#include "nes.h"

#include "core_state.inl"
#include "core_mappers.inl"
#include "core_gmap.inl"
#include "core_gaudio.inl"
#include "core_gmap2.inl"
#include "core_gmap3.inl"
#include "core_vs.inl"
#include "core_studybox.inl"
#include "nesanim.inl"
#include "core_anim.inl"
#include "core_ppu.inl"
#include "core_cpu.inl"
#include "core_apu.inl"
#include "core_misc.inl"

// small accessors for the headless test runner
namespace nes { }
int dbgVbl() { return nes::vbl; } int dbgS0() { return nes::s0; } int dbgOvf() { return nes::ovf; } int dbgIrq() { return nes::irq; } int dbgNmi() { return nes::nmi; } int dbgW() { return nes::w; } int dbgOa() { return nes::oa; }
