// FingerText for Notepad++ for Linux: included before every source file. Win32 and MSVC pieces
// the engine uses that the plugin SDK's stand-ins don't provide (implemented in ft_win32.cpp).
#pragma once
#include <windows.h>
#include <shlwapi.h>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <algorithm>
#include <string>

#ifdef __cplusplus
// MSVC's "secure" conversions
static inline int mbstowcs_s(size_t* converted, wchar_t* dst, size_t dstSize, const char* src, size_t count)
{
	size_t n = mbstowcs(dst, src, dstSize ? dstSize - 1 : 0);
	if (n == (size_t)-1) n = 0;
	if (dst && dstSize) dst[std::min(n, dstSize - 1)] = 0;
	if (converted) *converted = n + 1;
	(void)count;
	return 0;
}
static inline int wcstombs_s(size_t* converted, char* dst, size_t dstSize, const wchar_t* src, size_t count)
{
	size_t n = wcstombs(dst, src, dstSize ? dstSize - 1 : 0);
	if (n == (size_t)-1) n = 0;
	if (dst && dstSize) dst[std::min(n, dstSize - 1)] = 0;
	if (converted) *converted = n + 1;
	(void)count;
	return 0;
}
static inline char* _strupr(char* s) { for (char* p = s; p && *p; ++p) *p = (char)toupper((unsigned char)*p); return s; }
static inline char* _strlwr(char* s) { for (char* p = s; p && *p; ++p) *p = (char)tolower((unsigned char)*p); return s; }

// window focus has no meaning for other programs here (and Wayland does not allow it)
static inline BOOL SetForegroundWindow(HWND) { return FALSE; }
static inline HWND SetActiveWindow(HWND) { return nullptr; }
static inline BOOL EnumWindows(WNDENUMPROC, LPARAM) { return FALSE; }

#ifndef NPPM_DESTROYSCINTILLAHANDLE
#define NPPM_DESTROYSCINTILLAHANDLE (NPPMSG + 21)
#endif

// Windows time and locale formatting (date/time hotspots, backup file names)
#ifndef LOCALE_USER_DEFAULT
#define LOCALE_USER_DEFAULT 0x0400
#endif
#ifndef DATE_SHORTDATE
#define DATE_SHORTDATE 0x00000001
#define DATE_LONGDATE 0x00000002
#define TIME_NOSECONDS 0x00000002
#endif
typedef struct _SYSTEMTIME {
	WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
} SYSTEMTIME, *LPSYSTEMTIME;
void GetLocalTime(SYSTEMTIME* t);
int GetDateFormatW(DWORD locale, DWORD flags, const SYSTEMTIME* t, const wchar_t* format, wchar_t* out, int size);
int GetTimeFormatW(DWORD locale, DWORD flags, const SYSTEMTIME* t, const wchar_t* format, wchar_t* out, int size);
#define GetDateFormat GetDateFormatW
#define GetTimeFormat GetTimeFormatW

// Open/Save dialogs (import and export of .ftd files): a GTK file chooser
#ifndef OFN_FILEMUSTEXIST
#define OFN_HIDEREADONLY 0x00000004
#define OFN_FILEMUSTEXIST 0x00001000
#define OFN_EXPLORER 0x00080000
#define OFN_OVERWRITEPROMPT 0x00000002
#endif
typedef struct tagOFNW {
	DWORD lStructSize;
	HWND hwndOwner;
	HINSTANCE hInstance;
	LPCWSTR lpstrFilter;
	LPWSTR lpstrCustomFilter;
	DWORD nMaxCustFilter;
	DWORD nFilterIndex;
	LPWSTR lpstrFile;
	DWORD nMaxFile;
	LPWSTR lpstrFileTitle;
	DWORD nMaxFileTitle;
	LPCWSTR lpstrInitialDir;
	LPCWSTR lpstrTitle;
	DWORD Flags;
	WORD nFileOffset;
	WORD nFileExtension;
	LPCWSTR lpstrDefExt;
	LPARAM lCustData;
	void* lpfnHook;
	LPCWSTR lpTemplateName;
} OPENFILENAMEW, OPENFILENAME, *LPOPENFILENAMEW;
BOOL GetOpenFileNameW(OPENFILENAMEW* ofn);
BOOL GetSaveFileNameW(OPENFILENAMEW* ofn);
#define GetOpenFileName GetOpenFileNameW
#define GetSaveFileName GetSaveFileNameW

// a wide (UCS-4) path as the UTF-8 path file streams open here
std::string ft_path(const wchar_t* path);
// "cmd:" hotspots run through the shell; with wait, output is the command's output
bool ft_run_command(const char* cmd, bool wait, std::string& output);
// web requests (WinHTTP upstream) through the curl command
bool ft_http_to_file(const wchar_t* server, const wchar_t* request, const wchar_t* path);
// the default snippet package (a Windows resource upstream; a file next to the plugin here)
bool ft_default_package(std::string& text);
#endif
