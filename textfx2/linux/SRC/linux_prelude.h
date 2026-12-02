// TextFX2 for Notepad++ for Linux: force-included into every TextFX2 source.
// The ANSI ("A") Win32 calls TextFX uses, on top of the SDK's windows.h. The editor's text is
// UTF-8, so the single-byte character functions only change ASCII letters (bytes >= 0x80 are
// parts of UTF-8 sequences and must be left alone).
#pragma once
#include <windows.h>
#include <shlwapi.h>
#include <ctype.h>
#include <wctype.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

static inline int tfx_toupperA(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
static inline int tfx_tolowerA(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

// CharUpperA/CharLowerA: a pointer whose high bits are zero is a single character (Win32 rule)
static inline LPSTR CharUpperA(LPSTR s)
{
	if (((uintptr_t)s >> 16) == 0) return (LPSTR)(uintptr_t)tfx_toupperA((int)(uintptr_t)s);
	for (char* p = s; *p; ++p) *p = (char)tfx_toupperA((unsigned char)*p);
	return s;
}
static inline LPSTR CharLowerA(LPSTR s)
{
	if (((uintptr_t)s >> 16) == 0) return (LPSTR)(uintptr_t)tfx_tolowerA((int)(uintptr_t)s);
	for (char* p = s; *p; ++p) *p = (char)tfx_tolowerA((unsigned char)*p);
	return s;
}
static inline DWORD CharUpperBuffA(LPSTR s, DWORD n) { for (DWORD i = 0; i < n; ++i) s[i] = (char)tfx_toupperA((unsigned char)s[i]); return n; }
static inline DWORD CharLowerBuffA(LPSTR s, DWORD n) { for (DWORD i = 0; i < n; ++i) s[i] = (char)tfx_tolowerA((unsigned char)s[i]); return n; }
static inline DWORD CharUpperBuffW(LPWSTR s, DWORD n) { for (DWORD i = 0; i < n; ++i) s[i] = (WCHAR)towupper((wint_t)s[i]); return n; }
static inline DWORD CharLowerBuffW(LPWSTR s, DWORD n) { for (DWORD i = 0; i < n; ++i) s[i] = (WCHAR)towlower((wint_t)s[i]); return n; }
static inline BOOL IsCharUpperA(CHAR c) { return c >= 'A' && c <= 'Z'; }
static inline BOOL IsCharLowerA(CHAR c) { return c >= 'a' && c <= 'z'; }
static inline BOOL IsCharAlphaA(CHAR c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static inline BOOL IsCharAlphaNumericA(CHAR c) { return IsCharAlphaA(c) || (c >= '0' && c <= '9'); }
static inline BOOL IsCharUpperW(WCHAR c) { return iswupper((wint_t)c) != 0; }
static inline BOOL IsCharLowerW(WCHAR c) { return iswlower((wint_t)c) != 0; }

// ---------------------------------------------------------------- memory handles, clipboard, time (tfx_linux.cpp)
typedef DWORD LCID;
typedef short SHORT;
typedef struct _SYSTEMTIME {
	WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
} SYSTEMTIME, *PSYSTEMTIME, *LPSYSTEMTIME;

#define GMEM_FIXED     0x0000
#define GMEM_MOVEABLE  0x0002
#define GMEM_ZEROINIT  0x0040
#define GMEM_SHARE     0x2000
#define GMEM_DDESHARE  0x2000
#define GHND           (GMEM_MOVEABLE | GMEM_ZEROINIT)
#define GPTR           (GMEM_FIXED | GMEM_ZEROINIT)
#define CF_TEXT         1
#define CF_BITMAP       2
#define CF_METAFILEPICT 3
#define CF_SYLK         4
#define CF_DIF          5
#define CF_TIFF         6
#define CF_OEMTEXT      7
#define CF_DIB          8
#define CF_PALETTE      9
#define CF_PENDATA      10
#define CF_RIFF         11
#define CF_WAVE         12
#define CF_UNICODETEXT  13
#define CF_ENHMETAFILE  14
#define CF_HDROP        15
#define CF_LOCALE       16
#define VK_CAPITAL      0x14
#define LOCALE_USER_DEFAULT 0x0400
#define DATE_SHORTDATE  0x0001
#define DATE_LONGDATE   0x0002
#define TIME_NOSECONDS  0x0002

#ifdef __cplusplus
extern "C" {
#endif
HGLOBAL GlobalAlloc(UINT flags, SIZE_T n);
HGLOBAL GlobalReAlloc(HGLOBAL mem, SIZE_T n, UINT flags);
LPVOID GlobalLock(HGLOBAL mem);
BOOL GlobalUnlock(HGLOBAL mem);
SIZE_T GlobalSize(HGLOBAL mem);
HGLOBAL GlobalFree(HGLOBAL mem);
UINT RegisterClipboardFormatA(LPCSTR name);
int GetClipboardFormatNameA(UINT fmt, LPSTR buf, int max);
BOOL OpenClipboard(HWND owner);
BOOL EmptyClipboard(void);
HANDLE SetClipboardData(UINT fmt, HANDLE h);
BOOL CloseClipboard(void);
BOOL IsClipboardFormatAvailable(UINT fmt);
HANDLE GetClipboardData(UINT fmt);
int CountClipboardFormats(void);
UINT EnumClipboardFormats(UINT fmt);
SHORT GetAsyncKeyState(int vk);
void GetLocalTime(LPSYSTEMTIME st);
int GetDateFormatA(LCID, DWORD flags, const SYSTEMTIME* st, LPCSTR fmt, LPSTR out, int max);
int GetTimeFormatA(LCID, DWORD flags, const SYSTEMTIME* st, LPCSTR fmt, LPSTR out, int max);
#ifdef __cplusplus
}
#endif
#define RegisterClipboardFormat RegisterClipboardFormatA
#define GetClipboardFormatName GetClipboardFormatNameA
#define GetDateFormat GetDateFormatA
#define GetTimeFormat GetTimeFormatA

// ---------------------------------------------------------------- TextFX is an ANSI (non-UNICODE) program
// Its TCHAR/TEXT/MessageBox... are the "A" forms; the "A" calls take UTF-8 (tfx_linux.cpp).
#include <Scintilla.h>
#include <Notepad_plus_msgs.h>
#include <strings.h>
#undef TEXT
#define TEXT(s) s
#define TCHAR char
#define LPTSTR char*
#define LPCTSTR const char*
#undef MessageBox
#define MessageBox MessageBoxA
#undef lstrcmp
#undef lstrcmpi
#undef lstrlen
#define lstrcmp strcmp
#define lstrcmpi strcasecmp
#define lstrlen(s) ((int)strlen(s))
#define lstrcmpA strcmp
#define lstrlenA(s) ((int)strlen(s))
#define memicmp strncasecmp
#define L_JS L_JAVASCRIPT
#define VK_F5 0x74
#define NOERROR 0
#define ERROR_ALREADY_EXISTS 183
#define PAGE_READWRITE 0x04
#define VER_PLATFORM_WIN32_WINDOWS 1
#define VER_PLATFORM_WIN32_NT 2
#define CSIDL_DESKTOPDIRECTORY 0x0010
#define CSIDL_FAVORITES 0x0006
#define CSIDL_TEMPLATES 0x0015
#define CSIDL_INTERNET_CACHE 0x0020
#define CSIDL_COOKIES 0x0021
#define CSIDL_COMMON_FAVORITES 0x001f
#define CSIDL_COMMON_DESKTOPDIRECTORY 0x0019
#define CSIDL_COMMON_APPDATA 0x0023
#ifndef CSIDL_APPDATA
#define CSIDL_APPDATA 0x001a
#endif
#ifndef CSIDL_LOCAL_APPDATA
#define CSIDL_LOCAL_APPDATA 0x001c
#endif
#ifndef CSIDL_PERSONAL
#define CSIDL_PERSONAL 0x0005
#endif

typedef struct _OSVERSIONINFOA {
	DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId;
	CHAR szCSDVersion[128];
} OSVERSIONINFOA, OSVERSIONINFO;
typedef struct _WIN32_FIND_DATAA {
	DWORD dwFileAttributes;
	CHAR cFileName[MAX_PATH];
} WIN32_FIND_DATAA, WIN32_FIND_DATA;
typedef struct _SHITEMID { USHORT cb; BYTE abID[1]; } SHITEMID;
typedef struct _ITEMIDLIST { SHITEMID mkid; } ITEMIDLIST, *LPITEMIDLIST;
typedef const ITEMIDLIST* LPCITEMIDLIST;

// Win32 menus: TextFX rebuilds Notepad++'s menu bar with these; on Linux its submenus come from
// NPPM_LINUX_MENUITEM instead (tfx_linux.cpp), so they are inert.
#define MIIM_TYPE      0x00000010
#define MIIM_DATA      0x00000020
#define MIIM_CHECKMARKS 0x00000008
#define MFT_STRING     0x00000000
#define MFT_SEPARATOR  0x00000800
typedef struct tagMENUITEMINFOA {
	UINT cbSize, fMask, fType, fState, wID;
	HMENU hSubMenu;
	void *hbmpChecked, *hbmpUnchecked;
	ULONG_PTR dwItemData;
	LPSTR dwTypeData;
	UINT cch;
	void* hbmpItem;
} MENUITEMINFOA, *LPMENUITEMINFOA;
#define MENUITEMINFO MENUITEMINFOA
static inline BOOL InsertMenuItemA(HMENU, UINT, BOOL, const MENUITEMINFOA*) { return FALSE; }
static inline BOOL GetMenuItemInfoA(HMENU, UINT, BOOL, MENUITEMINFOA*) { return FALSE; }
static inline BOOL SetMenuItemInfoA(HMENU, UINT, BOOL, const MENUITEMINFOA*) { return FALSE; }
#define InsertMenuItem InsertMenuItemA
static inline int GetMenuItemCount(HMENU) { return 0; }
static inline UINT GetMenuItemID(HMENU, int) { return (UINT)-1; }
static inline BOOL DeleteMenu(HMENU, UINT, UINT) { return FALSE; }
static inline BOOL RemoveMenu(HMENU, UINT, UINT) { return FALSE; }
static inline HMENU CreateMenu(void) { return NULL; }
static inline int GetMenuStringA(HMENU, UINT, LPSTR, int, UINT) { return 0; }
static inline int GetMenuStringW(HMENU, UINT, LPWSTR, int, UINT) { return 0; }

#ifdef __cplusplus
extern "C" {
#endif
DWORD GetModuleFileNameA(HMODULE mod, LPSTR buf, DWORD size);
HANDLE CreateFileA(LPCSTR path, DWORD access, DWORD share, void* sa, DWORD disposition, DWORD flags, HANDLE tmpl);
BOOL DeleteFileA(LPCSTR path);
HINSTANCE ShellExecuteA(HWND, LPCSTR verb, LPCSTR file, LPCSTR params, LPCSTR dir, int show);
UINT GetPrivateProfileIntA(LPCSTR section, LPCSTR key, INT def, LPCSTR file);
DWORD GetPrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR def, LPSTR out, DWORD size, LPCSTR file);
BOOL WritePrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value, LPCSTR file);
DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR buf, DWORD size);
HANDLE FindFirstFileA(LPCSTR path, WIN32_FIND_DATAA* data);
BOOL FindClose(HANDLE h);
BOOL GetVersionExA(OSVERSIONINFOA* v);
HANDLE CreateFileMappingA(HANDLE file, void* sa, DWORD protect, DWORD hi, DWORD lo, LPCSTR name);
DWORD GetLastError(void);
HRESULT SHGetSpecialFolderLocation(HWND, int folder, LPITEMIDLIST* pidl);
BOOL SHGetPathFromIDListA(LPCITEMIDLIST pidl, LPSTR path);
char* itoa(int value, char* str, int radix);
#ifdef __cplusplus
}
#endif
#undef GetModuleFileName
#undef CreateFile
#undef DeleteFile
#undef ShellExecute
#undef GetPrivateProfileInt
#undef GetPrivateProfileString
#undef WritePrivateProfileString
#define GetModuleFileName GetModuleFileNameA
#define CreateFile CreateFileA
#define DeleteFile DeleteFileA
#define ShellExecute ShellExecuteA
#define GetPrivateProfileInt GetPrivateProfileIntA
#define GetPrivateProfileString GetPrivateProfileStringA
#define WritePrivateProfileString WritePrivateProfileStringA
#define GetEnvironmentVariable GetEnvironmentVariableA
#define FindFirstFile FindFirstFileA
#define GetVersionEx GetVersionExA
#define CreateFileMapping CreateFileMappingA
#define SHGetPathFromIDList SHGetPathFromIDListA
