#include "rewind.h"
#include "../nes.h"
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

// The newest snapshot is kept whole in 'cur'. Every older snapshot is stored as the difference (XOR) to its successor, run-length coded
// over the unchanged bytes, so going one frame back is "cur ^= delta". Most of a save state does not change from frame to frame, so a
// frame typically costs well under a kilobyte.
namespace rewinder {
static int limitSec = 30;
static std::deque<std::vector<uint8_t>> hist;
static std::vector<uint8_t> cur;
static size_t histBytes = 0;
static const size_t MAX_BYTES = 128u << 20;   // hard cap on memory, whatever the time limit says

static void putVar(std::vector<uint8_t>& o, size_t v) { while (v >= 0x80) { o.push_back((uint8_t)(v | 0x80)); v >>= 7; } o.push_back((uint8_t)v); }
static size_t getVar(const uint8_t*& p, const uint8_t* e) { size_t v = 0; int sh = 0; while (p < e) { uint8_t b = *p++; v |= (size_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; sh += 7; } return v; }

// delta = a XOR b as: [zero run][literal length][literal bytes] ... (the sizes of a and b are equal)
static std::vector<uint8_t> encode(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    std::vector<uint8_t> o; size_t n = a.size(), i = 0; o.reserve(256);
    while (i < n) {
        size_t z = i; while (z < n && a[z] == b[z]) z++;
        putVar(o, z - i); i = z; if (i >= n) break;
        size_t e = i;
        while (e < n) {
            if (a[e] == b[e]) { size_t k = e; while (k < n && a[k] == b[k] && k - e < 4) k++; if (k == n || k - e >= 4) break; e = k; }
            else e++;
        }
        putVar(o, e - i); for (size_t j = i; j < e; j++) o.push_back((uint8_t)(a[j] ^ b[j])); i = e;
    }
    return o;
}
static void applyDelta(std::vector<uint8_t>& s, const std::vector<uint8_t>& d) {
    const uint8_t* p = d.data(); const uint8_t* e = p + d.size(); size_t pos = 0, n = s.size();
    while (pos < n && p < e) {
        pos += getVar(p, e); if (pos >= n) break;
        size_t l = getVar(p, e); for (size_t j = 0; j < l && pos + j < n && p < e; j++) s[pos + j] ^= *p++;
        pos += l;
    }
}
static size_t maxFrames() { double ft = nes::FT > 1 ? nes::FT : 16.64; return (size_t)(limitSec * 1000.0 / ft) + 1; }
static void trim() { size_t mf = maxFrames(); while (!hist.empty() && (hist.size() > mf || histBytes > MAX_BYTES)) { histBytes -= hist.front().size(); hist.pop_front(); } }

void setLimitSeconds(int s) { limitSec = s < 0 ? 0 : s; if (!limitSec) clear(); else trim(); }
int limitSeconds() { return limitSec; }
void clear() { hist.clear(); std::vector<uint8_t>().swap(cur); histBytes = 0; }
double seconds() { return hist.size() * (nes::FT > 1 ? nes::FT : 16.64) / 1000.0; }

void capture() {
    if (!limitSec || !nes::running || nes::movieActive()) { if (!cur.empty()) clear(); return; }
    std::vector<uint8_t> s = nes::saveState();
    if (s.size() != cur.size()) { hist.clear(); histBytes = 0; cur = std::move(s); return; }
    std::vector<uint8_t> d = encode(s, cur); histBytes += d.size(); hist.push_back(std::move(d)); cur = std::move(s); trim();
}
bool step(int frames) {
    if (cur.empty()) return false;
    for (int i = 0; i < frames && !hist.empty(); i++) { applyDelta(cur, hist.back()); histBytes -= hist.back().size(); hist.pop_back(); }
    std::string err; if (!nes::loadState(cur.data(), cur.size(), err)) { clear(); return false; }
    return !hist.empty();
}
}
