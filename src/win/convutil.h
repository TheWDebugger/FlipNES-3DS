// Shared by the converter dialogs (wavconv.cpp, animconv.cpp): a worker thread with a small progress window, and a "save as" prompt.
#pragma once
#include "app.h"
#include <functional>

namespace tools {
struct Prog { volatile LONG pct = 0, cancel = 0, done = 0; const char* volatile what = "Starting..."; };
bool report(Prog* p, double fraction, const char* what);      // for use as a progress callback: false once Cancel was pressed
// Runs fn on a worker thread while a progress window (with Cancel) is shown and the main window is disabled. False if no thread could be started.
bool runWithProgress(HWND owner, const wchar_t* title, Prog& prog, const std::function<void()>& fn);
bool askSavePath(HWND owner, const std::wstring& srcPath, const wchar_t* suffix, const wchar_t* filter, const wchar_t* ext, const wchar_t* title, std::wstring& out);
}
