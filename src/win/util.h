// Small helpers for the Windows front end: UTF conversion, file IO, INI config, ZIP/inflate, PNG and GIF writers.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

std::wstring W(const std::string& s);
std::string U8(const std::wstring& s);
bool readFile(const std::wstring& path, std::vector<uint8_t>& out);
bool writeFile(const std::wstring& path, const void* d, size_t n);
bool fileExists(const std::wstring& path);
std::wstring dirName(const std::wstring& p);
std::wstring baseName(const std::wstring& p, bool withExt);
std::wstring extOf(const std::wstring& p);   // lower case, with dot
std::string  lower(std::string s);
void makeDirs(const std::wstring& path);

struct Ini {
    std::map<std::string, std::string> kv;
    bool load(const std::wstring& path);
    bool save(const std::wstring& path) const;
    int geti(const std::string& k, int def) const;
    double getd(const std::string& k, double def) const;
    std::string gets(const std::string& k, const std::string& def = "") const;
    void set(const std::string& k, int v);
    void setd(const std::string& k, double v);
    void sets(const std::string& k, const std::string& v);
};

// ZIP reading (stored and deflate). 'want' is a list of lower case extensions (".nes", ".fds" ...) or empty for any file.
struct ZipEntry { std::string name; uint32_t csize, usize, offset; int method; };
bool zipList(const std::vector<uint8_t>& zip, std::vector<ZipEntry>& out);
bool zipRead(const std::vector<uint8_t>& zip, const ZipEntry& e, std::vector<uint8_t>& out);
bool inflateRaw(const uint8_t* in, size_t n, std::vector<uint8_t>& out, size_t expect);

std::vector<uint8_t> pngEncode(const uint32_t* rgba, int w, int h);   // rgba: bytes R,G,B,A in memory order

struct GifWriter {
    int w = 0, h = 0; std::vector<uint8_t> out; bool open = false; int frames = 0;
    void begin(int width, int height);
    void frame(const uint32_t* rgba, int delayCs);
    std::vector<uint8_t> finish();
};
