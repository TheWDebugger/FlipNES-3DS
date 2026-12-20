#include "util.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <unordered_map>

std::wstring W(const std::string& s) { if (s.empty()) return L""; int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring r(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n); return r; }
std::string U8(const std::wstring& s) { if (s.empty()) return ""; int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr); std::string r(n, 0); WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n, nullptr, nullptr); return r; }
bool readFile(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; if (!GetFileSizeEx(h, &sz) || sz.QuadPart > (1LL << 30)) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart); size_t done = 0;
    while (done < out.size()) { DWORD got = 0; if (!ReadFile(h, &out[done], (DWORD)std::min<size_t>(out.size() - done, 1 << 24), &got, nullptr) || !got) break; done += got; }
    CloseHandle(h); return done == out.size();
}
bool writeFile(const std::wstring& path, const void* d, size_t n) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const uint8_t* p = (const uint8_t*)d; size_t done = 0;
    while (done < n) { DWORD put = 0; if (!WriteFile(h, p + done, (DWORD)std::min<size_t>(n - done, 1 << 24), &put, nullptr) || !put) break; done += put; }
    CloseHandle(h); return done == n;
}
bool fileExists(const std::wstring& path) { DWORD a = GetFileAttributesW(path.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
std::wstring dirName(const std::wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == std::wstring::npos ? L"" : p.substr(0, i); }
std::wstring baseName(const std::wstring& p, bool withExt) { size_t i = p.find_last_of(L"\\/"); std::wstring b = i == std::wstring::npos ? p : p.substr(i + 1); if (!withExt) { size_t d = b.find_last_of(L'.'); if (d != std::wstring::npos) b = b.substr(0, d); } return b; }
std::wstring extOf(const std::wstring& p) { size_t d = p.find_last_of(L'.'), s = p.find_last_of(L"\\/"); if (d == std::wstring::npos || (s != std::wstring::npos && d < s)) return L""; std::wstring e = p.substr(d); for (auto& c : e) c = (wchar_t)towlower(c); return e; }
std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
void makeDirs(const std::wstring& path) { for (size_t i = 3; i <= path.size(); i++) if (i == path.size() || path[i] == L'\\' || path[i] == L'/') CreateDirectoryW(path.substr(0, i).c_str(), nullptr); }

bool Ini::load(const std::wstring& path) {
    std::vector<uint8_t> d; if (!readFile(path, d)) return false; std::string s((char*)d.data(), d.size()); size_t i = 0;
    while (i < s.size()) { size_t j = s.find('\n', i); if (j == std::string::npos) j = s.size(); std::string l = s.substr(i, j - i); i = j + 1; if (!l.empty() && l.back() == '\r') l.pop_back(); size_t e = l.find('='); if (e != std::string::npos && l[0] != ';') kv[l.substr(0, e)] = l.substr(e + 1); }
    return true;
}
bool Ini::save(const std::wstring& path) const { std::string s = "; FlipNES settings\n"; for (auto& p : kv) s += p.first + "=" + p.second + "\n"; return writeFile(path, s.data(), s.size()); }
int Ini::geti(const std::string& k, int def) const { auto it = kv.find(k); return it == kv.end() ? def : atoi(it->second.c_str()); }
double Ini::getd(const std::string& k, double def) const { auto it = kv.find(k); return it == kv.end() ? def : atof(it->second.c_str()); }
std::string Ini::gets(const std::string& k, const std::string& def) const { auto it = kv.find(k); return it == kv.end() ? def : it->second; }
void Ini::set(const std::string& k, int v) { kv[k] = std::to_string(v); }
void Ini::setd(const std::string& k, double v) { char b[64]; snprintf(b, sizeof b, "%.6g", v); kv[k] = b; }
void Ini::sets(const std::string& k, const std::string& v) { kv[k] = v; }

// ---- inflate (RFC 1951), after zlib's puff -----------------------------------------------------------------
namespace {
struct Huff { short count[16]; short symbol[288]; };
struct Inf {
    const uint8_t* in; size_t n, pos = 0; uint32_t buf = 0; int cnt = 0; std::vector<uint8_t>* out; bool err = false;
    int bits(int need) { long val = buf; while (cnt < need) { if (pos >= n) { err = true; return 0; } val |= (long)in[pos++] << cnt; cnt += 8; } buf = (uint32_t)(val >> need); cnt -= need; return (int)(val & ((1L << need) - 1)); }
    int decode(const Huff& h) { int code = 0, first = 0, index = 0; for (int len = 1; len <= 15; len++) { code |= bits(1); if (err) return -1; int c = h.count[len]; if (code - c < first) return h.symbol[index + (code - first)]; index += c; first += c; first <<= 1; code <<= 1; } return -1; }
};
int construct(Huff& h, const short* length, int n) {
    for (int l = 0; l <= 15; l++) h.count[l] = 0; for (int s = 0; s < n; s++) h.count[length[s]]++;
    if (h.count[0] == n) return 0; int left = 1; for (int l = 1; l <= 15; l++) { left <<= 1; left -= h.count[l]; if (left < 0) return left; }
    short offs[16]; offs[1] = 0; for (int l = 1; l < 15; l++) offs[l + 1] = offs[l] + h.count[l];
    for (int s = 0; s < n; s++) if (length[s] != 0) h.symbol[offs[length[s]]++] = (short)s; return left;
}
const short LBASE[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258}, LEXT[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
const short DBASE[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577}, DEXT[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
bool codes(Inf& s, const Huff& lc, const Huff& dc) {
    for (;;) {
        int sym = s.decode(lc); if (sym < 0 || s.err) return false;
        if (sym < 256) s.out->push_back((uint8_t)sym);
        else if (sym == 256) return true;
        else { sym -= 257; if (sym >= 29) return false; int len = LBASE[sym] + s.bits(LEXT[sym]); int ds = s.decode(dc); if (ds < 0 || ds >= 30) return false; size_t dist = DBASE[ds] + s.bits(DEXT[ds]); if (s.err || dist > s.out->size()) return false; size_t from = s.out->size() - dist; for (int i = 0; i < len; i++) s.out->push_back((*s.out)[from + i]); }
        if (s.out->size() > (1u << 29)) return false;
    }
}
}
bool inflateRaw(const uint8_t* in, size_t n, std::vector<uint8_t>& out, size_t expect) {
    Inf s; s.in = in; s.n = n; s.out = &out; out.clear(); out.reserve(expect); int last;
    do {
        last = s.bits(1); int type = s.bits(2); if (s.err) return false;
        if (type == 0) { s.buf = 0; s.cnt = 0; if (s.pos + 4 > n) return false; unsigned len = in[s.pos] | in[s.pos + 1] << 8; s.pos += 4; if (s.pos + len > n) return false; out.insert(out.end(), in + s.pos, in + s.pos + len); s.pos += len; }
        else if (type == 1) { static Huff lc, dc; static bool init = false; if (!init) { short l[288]; int i = 0; for (; i < 144; i++) l[i] = 8; for (; i < 256; i++) l[i] = 9; for (; i < 280; i++) l[i] = 7; for (; i < 288; i++) l[i] = 8; construct(lc, l, 288); for (i = 0; i < 30; i++) l[i] = 5; construct(dc, l, 30); init = true; } if (!codes(s, lc, dc)) return false; }
        else if (type == 2) {
            int nlen = s.bits(5) + 257, ndist = s.bits(5) + 1, ncode = s.bits(4) + 4; if (nlen > 286 || ndist > 30) return false;
            static const short ord[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15}; short lengths[320]; int idx;
            for (idx = 0; idx < ncode; idx++) lengths[ord[idx]] = (short)s.bits(3); for (; idx < 19; idx++) lengths[ord[idx]] = 0;
            Huff lc, dc; if (construct(lc, lengths, 19) != 0) return false;
            idx = 0; while (idx < nlen + ndist) {
                int sym = s.decode(lc); if (sym < 0 || s.err) return false;
                if (sym < 16) lengths[idx++] = (short)sym;
                else { int len = 0, rep; if (sym == 16) { if (!idx) return false; len = lengths[idx - 1]; rep = 3 + s.bits(2); } else if (sym == 17) rep = 3 + s.bits(3); else rep = 11 + s.bits(7); if (idx + rep > nlen + ndist) return false; while (rep--) lengths[idx++] = (short)len; }
            }
            int e1 = construct(lc, lengths, nlen); if (e1 < 0 || (e1 > 0 && nlen - lc.count[0] != 1)) return false;
            int e2 = construct(dc, lengths + nlen, ndist); if (e2 < 0 || (e2 > 0 && ndist - dc.count[0] != 1)) return false;
            if (!codes(s, lc, dc)) return false;
        } else return false;
    } while (!last);
    return true;
}
static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd16(const uint8_t* p) { return p[0] | p[1] << 8; }
bool zipList(const std::vector<uint8_t>& z, std::vector<ZipEntry>& out) {
    out.clear(); if (z.size() < 22) return false; size_t e = z.size() - 22; bool found = false;
    for (size_t i = e + 1, lim = z.size() > 70000 ? z.size() - 70000 : 0; i-- > lim;) if (rd32(&z[i]) == 0x06054b50) { e = i; found = true; break; }
    if (!found) return false; uint32_t cnt = rd16(&z[e + 10]), off = rd32(&z[e + 16]);
    for (uint32_t k = 0; k < cnt; k++) {
        if (off + 46 > z.size() || rd32(&z[off]) != 0x02014b50) return false;
        ZipEntry en; en.method = rd16(&z[off + 10]); en.csize = rd32(&z[off + 20]); en.usize = rd32(&z[off + 24]); uint32_t nl = rd16(&z[off + 28]), xl = rd16(&z[off + 30]), cl = rd16(&z[off + 32]); en.offset = rd32(&z[off + 42]);
        if (off + 46 + nl > z.size()) return false; en.name.assign((const char*)&z[off + 46], nl); out.push_back(en); off += 46 + nl + xl + cl;
    }
    return true;
}
bool zipRead(const std::vector<uint8_t>& z, const ZipEntry& e, std::vector<uint8_t>& out) {
    if ((size_t)e.offset + 30 > z.size() || rd32(&z[e.offset]) != 0x04034b50) return false;
    size_t d = e.offset + 30 + rd16(&z[e.offset + 26]) + rd16(&z[e.offset + 28]); if (d + e.csize > z.size() || e.usize > (1u << 28)) return false;
    if (e.method == 0) { out.assign(z.begin() + d, z.begin() + d + e.csize); return true; }
    if (e.method == 8) return inflateRaw(&z[d], e.csize, out, e.usize) && out.size() == e.usize;
    return false;
}

// ---- PNG ----------------------------------------------------------------------------------------------------
static uint32_t crcTab[256]; static bool crcInit = false;
static uint32_t crc32u(uint32_t c, const uint8_t* d, size_t n) { if (!crcInit) { for (uint32_t i = 0; i < 256; i++) { uint32_t x = i; for (int k = 0; k < 8; k++) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1; crcTab[i] = x; } crcInit = true; } c = ~c; for (size_t i = 0; i < n; i++) c = crcTab[(c ^ d[i]) & 255] ^ (c >> 8); return ~c; }
static void be32(std::vector<uint8_t>& v, uint32_t x) { v.push_back(x >> 24); v.push_back(x >> 16); v.push_back(x >> 8); v.push_back(x); }
static void chunk(std::vector<uint8_t>& o, const char* t, const std::vector<uint8_t>& d) { be32(o, (uint32_t)d.size()); std::vector<uint8_t> td(t, t + 4); td.insert(td.end(), d.begin(), d.end()); o.insert(o.end(), td.begin(), td.end()); be32(o, crc32u(0, td.data(), td.size())); }
std::vector<uint8_t> pngEncode(const uint32_t* px, int w, int h) {
    std::vector<uint8_t> raw; raw.reserve((size_t)(w * 3 + 1) * h);
    for (int y = 0; y < h; y++) { raw.push_back(0); for (int x = 0; x < w; x++) { uint32_t c = px[y * w + x]; raw.push_back(c & 255); raw.push_back(c >> 8 & 255); raw.push_back(c >> 16 & 255); } }
    std::vector<uint8_t> z = {0x78, 0x01}; size_t pos = 0; uint32_t a = 1, b = 0;
    for (uint8_t c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    while (pos < raw.size() || raw.empty()) { size_t n = std::min<size_t>(65535, raw.size() - pos); bool fin = pos + n >= raw.size(); z.push_back(fin ? 1 : 0); z.push_back(n & 255); z.push_back(n >> 8); z.push_back(~n & 255); z.push_back((~n >> 8) & 255); z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n); pos += n; if (fin) break; }
    be32(z, (b << 16) | a);
    std::vector<uint8_t> o = {0x89, 'P', 'N', 'G', 13, 10, 26, 10}, ih; be32(ih, w); be32(ih, h); ih.push_back(8); ih.push_back(2); ih.push_back(0); ih.push_back(0); ih.push_back(0);
    chunk(o, "IHDR", ih); chunk(o, "IDAT", z); chunk(o, "IEND", {}); return o;
}

// ---- GIF ----------------------------------------------------------------------------------------------------
void GifWriter::begin(int width, int height) {
    w = width; h = height; out.clear(); frames = 0; open = true;
    const char* hd = "GIF89a"; out.insert(out.end(), hd, hd + 6);
    out.push_back(w & 255); out.push_back(w >> 8); out.push_back(h & 255); out.push_back(h >> 8); out.push_back(0x00); out.push_back(0); out.push_back(0);
    static const uint8_t ns[] = {0x21, 0xFF, 0x0B, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 0x03, 0x01, 0, 0, 0}; out.insert(out.end(), ns, ns + sizeof ns);
}
void GifWriter::frame(const uint32_t* px, int delayCs) {
    if (!open) return; size_t n = (size_t)w * h; std::vector<uint8_t> idx(n); std::vector<uint32_t> pal; std::unordered_map<uint32_t, int> m; bool quant = false;
    for (size_t i = 0; i < n && !quant; i++) { uint32_t c = px[i] & 0xFFFFFF; if (!m.count(c)) { if (pal.size() >= 256) { quant = true; break; } m[c] = (int)pal.size(); pal.push_back(c); } }
    if (!quant) for (size_t i = 0; i < n; i++) idx[i] = (uint8_t)m[px[i] & 0xFFFFFF];
    else { pal.clear(); for (int r = 0; r < 6; r++) for (int g = 0; g < 7; g++) for (int b = 0; b < 6; b++) pal.push_back((uint32_t)(r * 51) | (uint32_t)(g * 255 / 6) << 8 | (uint32_t)(b * 51) << 16);
        for (size_t i = 0; i < n; i++) { uint32_t c = px[i]; int r = ((c & 255) * 5 + 127) / 255, g = ((c >> 8 & 255) * 6 + 127) / 255, b = ((c >> 16 & 255) * 5 + 127) / 255; idx[i] = (uint8_t)((r * 7 + g) * 6 + b); } }
    int bitsN = 1; while ((1 << bitsN) < (int)pal.size()) bitsN++; if (bitsN > 8) bitsN = 8;
    out.push_back(0x21); out.push_back(0xF9); out.push_back(4); out.push_back(0x04); out.push_back(delayCs & 255); out.push_back(delayCs >> 8); out.push_back(0); out.push_back(0);
    out.push_back(0x2C); out.push_back(0); out.push_back(0); out.push_back(0); out.push_back(0); out.push_back(w & 255); out.push_back(w >> 8); out.push_back(h & 255); out.push_back(h >> 8); out.push_back(0x80 | (bitsN - 1));
    for (int i = 0; i < (1 << bitsN); i++) { uint32_t c = i < (int)pal.size() ? pal[i] : 0; out.push_back(c & 255); out.push_back(c >> 8 & 255); out.push_back(c >> 16 & 255); }
    int mcs = std::max(2, bitsN); out.push_back((uint8_t)mcs);
    std::vector<uint8_t> data; uint32_t acc = 0; int nb = 0; int cs = mcs + 1; int clear = 1 << mcs, eoi = clear + 1, next = eoi + 1;
    auto emit = [&](int code) { acc |= (uint32_t)code << nb; nb += cs; while (nb >= 8) { data.push_back(acc & 255); acc >>= 8; nb -= 8; } };
    std::unordered_map<uint32_t, int> dict; emit(clear); int prefix = idx[0];
    for (size_t i = 1; i < n; i++) {
        uint32_t key = (uint32_t)prefix << 8 | idx[i]; auto it = dict.find(key);
        if (it != dict.end()) { prefix = it->second; continue; }
        emit(prefix); if (next < 4096) { dict[key] = next++; if (next - 1 == (1 << cs) && cs < 12) cs++; } else { emit(clear); dict.clear(); cs = mcs + 1; next = eoi + 1; }
        prefix = idx[i];
    }
    emit(prefix); emit(eoi); if (nb > 0) data.push_back(acc & 255);
    for (size_t p = 0; p < data.size(); p += 255) { size_t k = std::min<size_t>(255, data.size() - p); out.push_back((uint8_t)k); out.insert(out.end(), data.begin() + p, data.begin() + p + k); }
    out.push_back(0); frames++;
}
std::vector<uint8_t> GifWriter::finish() { out.push_back(0x3B); open = false; return out; }
