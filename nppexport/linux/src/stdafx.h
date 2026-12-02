// NppExport for Notepad++ for Linux: replaces upstream's stdafx.h. The exporters build their
// output in a Win32 global memory block; here that is plain heap memory, and the clipboard
// format registration is not needed (npp_export_linux.cpp offers text/html, text/rtf, text/plain).
#pragma once
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <strings.h>

#ifndef GMEM_MOVEABLE
#define GMEM_MOVEABLE 0x0002
#endif
#ifndef GMEM_DDESHARE
#define GMEM_DDESHARE 0x2000
#endif
#ifndef CF_TEXT
#define CF_TEXT 1
#endif

static inline HGLOBAL GlobalAlloc(UINT, size_t n) { return calloc(n ? n : 1, 1); }
static inline void* GlobalLock(HGLOBAL h) { return h; }
static inline BOOL GlobalUnlock(HGLOBAL) { return TRUE; }
static inline HGLOBAL GlobalFree(HGLOBAL h) { free(h); return nullptr; }
static inline UINT RegisterClipboardFormat(const wchar_t*) { return 1; }
static inline int lstrcmpiA(const char* a, const char* b) { return strcasecmp(a, b); }
