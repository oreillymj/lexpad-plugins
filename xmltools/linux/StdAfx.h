// XML Tools for Notepad++ for Linux: replaces the MFC precompiled header.
// Provides the Win32 stand-ins (SDK windows.h), a small CStringW (the only MFC class the shared
// tool code uses) and a clipboard stand-in for the Get-current-XPath command.
#pragma once
#ifndef XMLTOOLS_LINUX_STDAFX_H
#define XMLTOOLS_LINUX_STDAFX_H

#include <windows.h>
#include <tchar.h>
#include <shlwapi.h>
#include <Notepad_plus_msgs.h>
#include <menuCmdID.h>
#include <Scintilla.h>
#include <PluginInterface.h>
#include <glib.h>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <algorithm>

#define __AFXWIN_H__ 1

// ---------------------------------------------------------------- CStringW
class CStringW : public std::wstring
{
public:
	CStringW() {}
	CStringW(const std::wstring& s) : std::wstring(s) {}
	CStringW(const wchar_t* s) : std::wstring(s ? s : L"") {}
	CStringW(const char* s) : std::wstring(fromUtf8(s)) {}

	operator const wchar_t*() const { return c_str(); }
	const wchar_t* GetString() const { return c_str(); }
	wchar_t* GetBuffer() { return data(); }
	int GetLength() const { return static_cast<int>(size()); }
	bool IsEmpty() const { return empty(); }
	void Empty() { clear(); }
	CStringW Left(int n) const { return CStringW(substr(0, n < 0 ? 0 : static_cast<size_t>(n))); }
	int CompareNoCase(const wchar_t* s) const
	{
		std::wstring a = *this, b = s ? s : L"";
		for (auto& c : a) c = towlower(c);
		for (auto& c : b) c = towlower(c);
		return a.compare(b);
	}
	using std::wstring::operator+=;
	CStringW& operator+=(const char* s) { append(fromUtf8(s)); return *this; }
	CStringW& operator=(const char* s) { assign(fromUtf8(s)); return *this; }
	CStringW& operator=(const wchar_t* s) { assign(s ? s : L""); return *this; }
	CStringW& operator=(const std::wstring& s) { assign(s); return *this; }

	static std::wstring fromUtf8(const char* s)
	{
		glong n = 0;
		gunichar* u = g_utf8_to_ucs4(s ? s : "", -1, nullptr, &n, nullptr);
		if (!u) {   // not UTF-8: take the bytes as Latin-1
			std::wstring r;
			for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); p && *p; ++p) r += static_cast<wchar_t>(*p);
			return r;
		}
		std::wstring r(reinterpret_cast<wchar_t*>(u), static_cast<size_t>(n));
		g_free(u);
		return r;
	}
};
typedef CStringW CString;

// ---------------------------------------------------------------- clipboard (CF_UNICODETEXT only)
#define CF_UNICODETEXT 13
#define GMEM_MOVEABLE  0x0002
#define GMEM_DDESHARE  0x2000
static inline BOOL OpenClipboard(HWND) { return TRUE; }
static inline BOOL EmptyClipboard() { return TRUE; }
static inline BOOL CloseClipboard() { return TRUE; }
static inline HGLOBAL GlobalAlloc(UINT, size_t n) { return calloc(n ? n : 1, 1); }
static inline void* GlobalLock(HGLOBAL h) { return h; }
static inline BOOL GlobalUnlock(HGLOBAL) { return TRUE; }
// Puts the wide string on the desktop clipboard; the memory is released (Windows takes ownership)
HANDLE SetClipboardData(UINT format, HANDLE h);

#endif
