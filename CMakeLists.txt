cmake_minimum_required(VERSION 3.15)
project(FlipNES LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Link the Visual C++ runtime statically (/MT) so FlipNES.exe runs on a clean Windows install without the VC++ redistributable
# (the MinGW build is already fully static). Needs CMake 3.15+ (policy CMP0091).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The emulation core is portable C++ (it also builds on Linux, which is how it is tested against the original JavaScript).
add_library(nes_core STATIC src/nes_core.cpp src/asm6502.cpp)
target_include_directories(nes_core PUBLIC src)
if(MSVC)
  target_compile_options(nes_core PRIVATE /utf-8 /O2 /wd4244 /wd4267 /wd4146)
  target_compile_definitions(nes_core PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(nes_core PRIVATE -O2)
endif()

if(WIN32)
  enable_language(RC)
  add_executable(FlipNES WIN32
    src/win/main.cpp src/win/tools.cpp src/win/video.cpp src/win/audio.cpp src/win/input.cpp src/win/util.cpp src/win/rewind.cpp
    src/win/wavconv.cpp src/win/animconv.cpp src/wav2studybox.cpp src/tapeprep.cpp src/nesanim_conv.cpp
    src/win/flipnes.rc)
  target_link_libraries(FlipNES PRIVATE nes_core user32 gdi32 comctl32 comdlg32 winmm shell32 kernel32)
  target_compile_definitions(FlipNES PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  if(MSVC)
    target_compile_options(FlipNES PRIVATE /utf-8 /O2 /wd4244 /wd4267)
    target_link_options(FlipNES PRIVATE /MANIFEST:NO)   # the manifest is embedded by flipnes.rc
  else()
    target_link_options(FlipNES PRIVATE -static -static-libgcc -static-libstdc++ -mwindows)
  endif()
endif()

# Headless test runner (Linux or Windows): used by tests/compare.py
add_executable(headless EXCLUDE_FROM_ALL tests/headless.cpp)
target_link_libraries(headless PRIVATE nes_core)
