// .nesanim: a NES animation container. Video is a sequence of 256x240 frames stored as NES palette indices (0..63), audio is an NSF tune
// (played by the real emulated CPU/APU through a tiny driver) and/or a PCM track (mixed into the output like the Study Box tape audio).
// This header is portable (no Windows code). The implementation is src/nesanim.inl, which nes_core.cpp includes, so everything that links
// the core can use it. The format is documented in docs/NESANIM_FORMAT.md.
//
//   file   := "NANM" version:u8 reserved:u8[3] chunk*
//   chunk  := tag:char[4] length:u32 payload[length]            (little endian; unknown tags are skipped)
//   INFO   := region:u8 loopMode:u8 loopCount:u16 width:u16 height:u16 frameCount:u32 totalMs:u32 palMatch:u8 palIdLen:u8 palId titleLen:u8 title
//   "PAL " := 64 x (R,G,B)                                       the palette the picture was matched against (optional)
//   VIDE   := frameCount:u32 { delayMs:u16 type:u8 size:u32 data[size] }*
//   "NSF " := song:u8 (1-based) reserved:u8[3] nsfFile...
//   "PCM " := kind:u8 (0 = 16-bit mono PCM, 1 = FLAC) reserved:u8[3] rate:u32 samples:u32 data...
//   META   := UTF-8 "key=value" lines (optional)
//   "CRC " := crc32:u32 of every byte before this chunk's header (optional, last)
#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace nanim {

static const int W = 256, H = 240, PIXELS = W * H;
static const int VERSION = 1;

// frame types
enum { FR_RAW = 0, FR_KEY = 1, FR_DELTA = 2, FR_SAME = 3 };
//   0 raw      61440 bytes, one palette index per pixel
//   1 key      packbits run-length coded indices (a complete picture)
//   2 delta    packbits run-length coded; byte 0xFF = pixel unchanged from the previous frame, otherwise the new index
//   3 same     identical to the previous frame (no data)

// loop modes
enum { LOOP_AUDIO_ONCE = 0, LOOP_AUDIO_LOOPS = 1, LOOP_ALL_TOGETHER = 2 };
//   0  the picture loops by itself; the audio (PCM and NSF) plays once / runs on
//   1  the picture loops by itself; the PCM track also loops by itself (the NSF runs on)
//   2  everything restarts together whenever the picture loops (the PCM restarts, the NSF is initialised again)

struct FrameRef { uint32_t off = 0, size = 0; uint16_t delayMs = 100; uint8_t type = FR_KEY; };

struct File {
    int version = VERSION, region = 0 /*0 NTSC, 1 PAL*/, loopMode = 0, loopCount = 0 /*0 = forever*/, width = W, height = H;
    uint32_t frameCount = 0, totalMs = 0;
    int palMatch = 0;                          // percent of pixels that matched the palette exactly when the file was made
    std::string palId, title, meta;
    bool hasPal = false; uint32_t pal[64] = {};          // 0x00RRGGBB
    std::vector<FrameRef> frames;
    std::vector<uint8_t> data;                 // the whole file (frames, NSF and PCM are slices of it)
    bool hasNsf = false; int nsfSong = 1; size_t nsfOff = 0, nsfLen = 0;
    bool hasPcm = false; int pcmKind = 0; uint32_t pcmRate = 0, pcmCount = 0; size_t pcmOff = 0, pcmLen = 0;
    bool crcChecked = false;
};

bool isNesAnim(const uint8_t* d, size_t n);
bool parse(const uint8_t* d, size_t n, File& f, std::string& err);
// Decodes frame idx into buf (PIXELS bytes). For delta / same frames buf must already hold frame idx-1. Returns false if the frame data is damaged.
bool decodeFrame(const File& f, int idx, uint8_t* buf);
std::string describe(const File& f);       // multi-line human readable summary

// ---- run-length coding (exposed for tests) ----
void rleEncode(const uint8_t* s, size_t n, std::vector<uint8_t>& out);
bool rleDecode(const uint8_t* s, size_t n, uint8_t* out, size_t outN);

// ---- building ----
// Compresses the picture one frame at a time (only the previous frame is kept in memory).
class VideoEncoder {
public:
    explicit VideoEncoder(int keyInterval = 30) : ki_(keyInterval < 1 ? 1 : keyInterval) {}
    void add(const uint8_t* idx, int delayMs);             // idx: PIXELS palette indices (0..63); every keyInterval-th frame is a complete picture
    uint32_t frames() const { return n_; }
    uint64_t totalMs() const { return ms_; }
    const std::vector<uint8_t>& body() const { return body_; }   // the frame records (without the leading frame count)
private:
    int ki_; uint32_t n_ = 0; uint64_t ms_ = 0; std::vector<uint8_t> body_, prev_, cur_, rle_, del_;
};

struct BuildIn {
    int region = 0, loopMode = 0, loopCount = 0;
    std::string title, meta;
    const VideoEncoder* video = nullptr;                  // required
    bool hasPal = false; uint32_t pal[64] = {}; std::string palId; int palMatch = 0;
    std::vector<uint8_t> nsf; int nsfSong = 1;
    bool hasPcm = false; int pcmKind = 0; uint32_t pcmRate = 0, pcmCount = 0; std::vector<uint8_t> pcmData;
};
bool build(const BuildIn& in, std::vector<uint8_t>& out, std::string& err);

// ---- NSF ----
struct NsfInfo {
    int version = 1, songs = 1, start = 1, load = 0x8000, init = 0x8000, play = 0x8000, ntscUs = 16639, palUs = 19997, flags = 0, expansion = 0;
    bool banked = false; uint8_t banks[8] = {};
    std::string title, artist, copyright;
    size_t dataOff = 0x80, dataLen = 0;
    bool pal() const { return (flags & 1) && !(flags & 2); }          // PAL-only tune
};
bool nsfParse(const uint8_t* d, size_t n, NsfInfo& out, std::string& err);
std::string nsfExpansionNames(int bits);                               // "VRC6, Namco 163" ... or ""

// The 6502 driver that sits at $5400-$54FF of the synthetic NSF cartridge (see core_anim.inl for how the core uses it).
struct Driver { uint8_t code[256] = {}; int playUs = 16639; };
// Builds an iNES image (mapper 31) that holds the NSF data, plus the driver for song (1-based) and region. nsf == nullptr builds a silent
// cartridge (used for pictures with PCM audio only).
bool makeCart(const uint8_t* nsf, size_t n, int song, int region, std::vector<uint8_t>& ines, Driver& drv, std::string& err);

uint32_t crc32(const uint8_t* d, size_t n);

}  // namespace nanim
