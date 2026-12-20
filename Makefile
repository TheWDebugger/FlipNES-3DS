# FlipNES - Makefile for MSYS2 (MinGW-w64).
#
#   One-time setup, in the "MSYS2 MINGW64" shell (not the plain MSYS shell):
#       pacman -S --needed make mingw-w64-x86_64-gcc
#   Then, in this folder:
#       make            builds build/FlipNES.exe
#       make clean
#
# Variables you can override:  make CXX=g++ WINDRES=windres  (defaults below work in the MINGW64 shell)

CXX     ?= g++
WINDRES ?= windres

CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -Isrc -MMD -MP -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN
LDFLAGS  += -static -static-libgcc -static-libstdc++ -mwindows
LDLIBS   += -luser32 -lgdi32 -lcomctl32 -lcomdlg32 -lwinmm -lshell32

OBJDIR := build/obj
SRCS   := src/asm6502.cpp src/nes_core.cpp src/win/main.cpp src/win/tools.cpp src/win/video.cpp src/win/audio.cpp src/win/input.cpp src/win/util.cpp src/win/rewind.cpp src/win/wavconv.cpp src/win/animconv.cpp src/wav2studybox.cpp src/tapeprep.cpp src/nesanim_conv.cpp
OBJS   := $(patsubst src/%.cpp,$(OBJDIR)/%.o,$(SRCS)) $(OBJDIR)/flipnes_res.o
TARGET := build/FlipNES.exe

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(OBJS) -o $@ $(LDFLAGS) $(LDLIBS)
	@echo Built $@

$(OBJDIR)/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJDIR)/flipnes_res.o: src/win/flipnes.rc src/win/flipnes.ico src/win/flipnes.manifest
	@mkdir -p $(dir $@)
	$(WINDRES) -I src/win $< -O coff -o $@

clean:
	rm -rf build

.PHONY: all clean
-include $(OBJS:.o=.d)
