[NESANIM_FORMAT.md](https://github.com/user-attachments/files/35962555/NESANIM_FORMAT.md)
# The `.nesanim` format (version 1)

A `.nesanim` file is a NES animation: a 256x240 picture sequence stored as **NES palette indices**, plus optional audio from an **NSF tune**
(played by the emulated 2A03) and/or a **PCM track**. All numbers are little endian.

```
file   := "NANM"  version:u8  reserved:u8[3]  chunk*
chunk  := tag:char[4]  length:u32  payload[length]        unknown tags are skipped
```

| chunk | contents |
|---|---|
| `INFO` (required) | `region:u8` (0 NTSC, 1 PAL) `loopMode:u8` `loopCount:u16` (0 = forever) `width:u16` `height:u16` (both must be 256 / 240) `frameCount:u32` `totalMs:u32` `palMatch:u8` (% of pixels that were exact palette colours) `palIdLen:u8` `palId` `titleLen:u8` `title` |
| `PAL ` | 64 x `R,G,B`: the palette the picture was matched against. The emulator shows the animation with it (File-menu option "Use the palette stored in the file"). |
| `VIDE` (required) | `frameCount:u32`, then per frame `delayMs:u16` `type:u8` `size:u32` `data[size]` |
| `NSF ` | `song:u8` (1-based) `reserved:u8[3]` followed by the complete `.nsf` file |
| `PCM ` | `kind:u8` (0 = 16-bit mono PCM, 1 = FLAC) `reserved:u8[3]` `rate:u32` `samples:u32` followed by the data |
| `META` | UTF-8 `key=value` lines (source file names, tool) |
| `CRC ` | `crc32:u32` (zlib CRC-32) of every byte before this chunk's header; if present it is checked |

## Frames

Pixel values are NES palette indices 0..63. Frame types:

| type | meaning |
|---|---|
| 0 raw | 61440 bytes, one index per pixel |
| 1 key | packbits run-length coded picture (complete) |
| 2 delta | packbits run-length coded; `0xFF` = unchanged from the previous frame, anything else is the new index |
| 3 same | identical to the previous frame (`size` = 0) |

Frame 0 must be type 0 or 1. The converter writes a complete picture at least every 30 frames, so seeking never decodes more than 29 frames.
A delay of 0 is played as 100 ms. Packbits: control byte `c < 128` = `c+1` literal bytes follow; `c >= 128` = the next byte repeated `c-126` times (2..129).

The converter never picks the "blacker than black" duplicates (`$0D $0E $1D $1E $1F $2E $2F $3E $3F`); black is always `$0F`.

## Loop modes (`INFO.loopMode`)

| value | picture | PCM | NSF |
|---|---|---|---|
| 0 | loops by itself | plays once | runs on |
| 1 | loops by itself | loops by itself | runs on |
| 2 | loops | restarts with every picture loop | initialised again with every picture loop |

With a finite `loopCount` the picture holds its last frame; in mode 2 the audio stops too.

## Audio

* **NSF**: the tune runs on the real emulated CPU/APU. The player builds a mapper 31 cartridge from the NSF data and a small 6502 driver that clears RAM,
  sets the eight 4 KB banks (`$5FF8-$5FFF`), calls INIT with A = song-1 and X = region (0 NTSC / 1 PAL), then calls PLAY from the NMI as often as the
  tune's play speed (header `$6E` / `$78`) asks. **Expansion chips (VRC6, VRC7, FDS, MMC5, N163, 5B) are not played**; the converter warns about them.
  NSFs that load below `$8000` are refused.
* **PCM**: mixed into the output at a default level of 50 % (Emulation > Animation > PCM audio level). It follows the picture clock, so fast forward and
  rewind keep sound and picture together. PCM is only heard with the APU output mode (not the MIDI modes), as with Study Box tape audio.

## Making files

* Windows: **File > Convert a GIF (+ NSF / .wav) to .nesanim...** (or drop a `.gif` / `.nsf` on the window).
* Anywhere: `tools/nesanim_cli.cpp` (see the comment at its top for the build line and options), e.g.

      nesanim_cli intro.gif -o intro.nesanim --nsf tune.nsf --song 2 --wav voice.wav --loop-mode 2
      nesanim_cli intro.gif --detect            # just report which palette the GIF uses
      nesanim_cli --info intro.nesanim

## Palette detector

Every palette FlipNES knows (the one selected in the emulator, the original FlipNES palette and all presets) is scored against the colours that the GIF
really uses, weighted by pixel count: the share of pixels that equal a palette colour exactly, and the average "redmean" colour distance. The best match
(lowest error) is used unless you pick one. Colours that are not in the palette are snapped to the nearest NES colour.
