// minimal stand-in so util.cpp can be compiled and tested on Linux
#pragma once
#include <cstdint>
#include <cwctype>
#include <string>
typedef void* HANDLE; typedef unsigned long DWORD; typedef int BOOL; typedef const wchar_t* LPCWSTR; typedef wchar_t* LPWSTR;
union LARGE_INTEGER { long long QuadPart; };
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define GENERIC_READ 1
#define GENERIC_WRITE 2
#define FILE_SHARE_READ 1
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define CP_UTF8 65001
inline int MultiByteToWideChar(unsigned, DWORD, const char* s, int n, wchar_t* o, int m) { if (!o) return n; for (int i = 0; i < n; i++) o[i] = (unsigned char)s[i]; return n; }
inline int WideCharToMultiByte(unsigned, DWORD, const wchar_t* s, int n, char* o, int m, const char*, int*) { if (!o) return n; for (int i = 0; i < n; i++) o[i] = (char)s[i]; return n; }
inline HANDLE CreateFileW(LPCWSTR, DWORD, DWORD, void*, DWORD, DWORD, void*) { return INVALID_HANDLE_VALUE; }
inline BOOL GetFileSizeEx(HANDLE, LARGE_INTEGER*) { return 0; }
inline BOOL ReadFile(HANDLE, void*, DWORD, DWORD*, void*) { return 0; }
inline BOOL WriteFile(HANDLE, const void*, DWORD, DWORD*, void*) { return 0; }
inline BOOL CloseHandle(HANDLE) { return 1; }
inline DWORD GetFileAttributesW(LPCWSTR) { return INVALID_FILE_ATTRIBUTES; }
inline BOOL CreateDirectoryW(LPCWSTR, void*) { return 0; }
