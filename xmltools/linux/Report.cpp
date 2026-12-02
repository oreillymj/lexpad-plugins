// XML Tools for Notepad++ for Linux: Report helper class. Same behaviour as upstream's Report.cpp
// (by Nicolas Crittin, GPL-3.0-or-later) for messages, the error log and trimming; conversions use
// UTF-8 <-> UTF-32 (GLib) because wchar_t is 32-bit and Scintilla text is UTF-8 here.
#include "StdAfx.h"
#include "Report.h"
#include <cstdarg>
#include <cwctype>

extern NppData nppData;

namespace {
const int MAX_BUFFER = 4096;
std::wstring currentLog;

std::wstring vformat(const wchar_t* s, va_list args)
{
	std::wstring fmt = Report::wideFormat(s);
	std::wstring buf(MAX_BUFFER, L'\0');
	int n = vswprintf(&buf[0], MAX_BUFFER - 1, fmt.c_str(), args);
	if (n < 0) {   // truncated (or a conversion error): keep what was written
		buf[MAX_BUFFER - 1] = 0;
		n = static_cast<int>(wcslen(buf.c_str()));
	}
	buf.resize(static_cast<size_t>(n));
	return buf;
}

void box(const std::wstring& msg, UINT icon)
{
	if (!msg.empty()) ::MessageBoxW(nppData._nppHandle, msg.c_str(), L"XML Tools plugin", MB_OK | icon);
}
}

std::wstring Report::wideFormat(const wchar_t* fmt)
{
	std::wstring r;
	for (const wchar_t* p = fmt; p && *p; ++p) {
		r += *p;
		if (*p != L'%') continue;
		if (p[1] == L'%') { r += *++p; continue; }
		// copy flags, width, precision; remember a length modifier
		bool hasLen = false;
		while (p[1] && wcschr(L"-+ #0123456789.*", p[1])) r += *++p;
		while (p[1] && wcschr(L"hlLqjzt", p[1])) { hasLen = true; r += *++p; }
		if (!p[1]) break;
		wchar_t c = *++p;
		if (!hasLen && (c == L's' || c == L'c')) { r += L'l'; r += c; }
		else if (!hasLen && c == L'S') r += L's';
		else if (!hasLen && c == L'C') r += L'c';
		else r += c;
	}
	return r;
}

std::string Report::narrowFormat(const char* fmt)
{
	std::string r;
	for (const char* p = fmt; p && *p; ++p) {
		r += *p;
		if (*p != '%') continue;
		if (p[1] == '%') { r += *++p; continue; }
		bool hasLen = false;
		while (p[1] && strchr("-+ #0123456789.*", p[1])) r += *++p;
		while (p[1] && strchr("hlLqjzt", p[1])) { hasLen = true; r += *++p; }
		if (!p[1]) break;
		char c = *++p;
		if (!hasLen && c == 'S') r += "ls";
		else if (!hasLen && c == 'C') r += "lc";
		else r += c;
	}
	return r;
}

void Report::_printf_err(const wchar_t* s, ...)
{
	if (!s || !*s) return;
	va_list a; va_start(a, s); std::wstring m = vformat(s, a); va_end(a);
	box(m, MB_ICONEXCLAMATION);
}

void Report::_fprintf_err(void*, const wchar_t* s, ...)
{
	if (!s || !*s) return;
	va_list a; va_start(a, s); std::wstring m = vformat(s, a); va_end(a);
	box(m, MB_ICONEXCLAMATION);
}

void Report::_printf_inf(const wchar_t* s, ...)
{
	if (!s || !*s) return;
	va_list a; va_start(a, s); std::wstring m = vformat(s, a); va_end(a);
	box(m, MB_ICONINFORMATION);
}

void Report::_fprintf_inf(void*, const wchar_t* s, ...)
{
	if (!s || !*s) return;
	va_list a; va_start(a, s); std::wstring m = vformat(s, a); va_end(a);
	box(m, MB_ICONINFORMATION);
}

void Report::_printf_inf(const std::wstring& ws) { box(ws, MB_ICONINFORMATION); }
void Report::_printf_inf(const std::string& s) { box(utf8ToUcs2(s), MB_ICONINFORMATION); }
void Report::_printf_err(const std::wstring& ws) { box(ws, MB_ICONEXCLAMATION); }
void Report::_printf_err(const std::string& s) { box(utf8ToUcs2(s), MB_ICONEXCLAMATION); }

std::wstring Report::str_format(const wchar_t* s, ...)
{
	if (!s || !*s) return L"";
	va_list a; va_start(a, s); std::wstring m = vformat(s, a); va_end(a);
	return m;
}

std::string Report::str_format(const char* s, ...)
{
	if (!s || !*s) return "";
	std::string fmt = narrowFormat(s);
	char buffer[MAX_BUFFER];
	va_list a; va_start(a, s);
	vsnprintf(buffer, MAX_BUFFER - 1, fmt.c_str(), a);
	va_end(a);
	buffer[MAX_BUFFER - 1] = 0;
	return buffer;
}

CStringW Report::cstring(const wchar_t* s, ...)
{
	if (!s || !*s) return CStringW();
	va_list a; va_start(a, s); std::wstring m = vformat(s, a); va_end(a);
	return CStringW(m);
}

void Report::clearLog() { currentLog.clear(); }
std::wstring Report::getLog() { return currentLog; }

void Report::registerError(const char* s) { currentLog += L"ERROR - "; currentLog += utf8ToUcs2(s ? s : "(null)"); currentLog += L"\r\n"; }
void Report::registerError(const wchar_t* s) { currentLog += L"ERROR - "; currentLog += s ? s : L""; currentLog += L"\r\n"; }
void Report::registerWarn(const char* s) { currentLog += L"WARN - "; currentLog += utf8ToUcs2(s ? s : "(null)"); currentLog += L"\r\n"; }
void Report::registerWarn(const wchar_t* s) { currentLog += L"WARN - "; currentLog += s ? s : L""; currentLog += L"\r\n"; }
void Report::registerMessage(const char* s) { currentLog += utf8ToUcs2(s ? s : "(null)"); currentLog += L"\r\n"; }
void Report::registerMessage(const wchar_t* s) { currentLog += s ? s : L""; currentLog += L"\r\n"; }

void Report::strcpy(char* dest, const wchar_t* src) { std::string s = ucs2ToUtf8(src ? src : L""); ::strcpy(dest, s.c_str()); }
void Report::strcpy(char* dest, std::wstring& src) { std::string s = ucs2ToUtf8(src); ::strcpy(dest, s.c_str()); }
void Report::strcpy(wchar_t* dest, const wchar_t* src) { wcscpy(dest, src ? src : L""); }
void Report::strcpy(wchar_t* dest, std::wstring& src) { wcscpy(dest, src.c_str()); }

std::string Report::to_lowercase(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return text;
}

bool Report::ends_with(std::string const& text, std::string const& suffix)
{
	return text.length() >= suffix.length() && 0 == text.compare(text.length() - suffix.length(), suffix.length(), suffix);
}

std::string Report::narrow(const std::wstring& ws) { return ucs2ToUtf8(ws); }
std::wstring Report::widen(const char* s) { return utf8ToUcs2(s ? s : ""); }
std::wstring Report::widen(const std::string& s) { return utf8ToUcs2(s); }

std::string Report::trimleft(const std::string& s)
{
	size_t i = 0;
	while (i < s.length() && isspace(static_cast<unsigned char>(s[i]))) ++i;
	return s.substr(i);
}

std::string Report::trimright(const std::string& s)
{
	size_t i = s.length();
	while (i > 0 && isspace(static_cast<unsigned char>(s[i - 1]))) --i;
	return s.substr(0, i);
}

std::string Report::trim(const std::string& s) { return trimleft(trimright(s)); }

std::wstring Report::wtrimleft(const std::wstring& s)
{
	size_t i = 0;
	while (i < s.length() && iswspace(s[i])) ++i;
	return s.substr(i);
}

std::wstring Report::wtrimright(const std::wstring& s)
{
	size_t i = s.length();
	while (i > 0 && iswspace(s[i - 1])) --i;
	return s.substr(0, i);
}

std::wstring Report::wtrim(const std::wstring& s) { return wtrimleft(wtrimright(s)); }

wchar_t* Report::char2wchar(const char* s)
{
	std::wstring w = utf8ToUcs2(s ? s : "");
	wchar_t* r = new wchar_t[w.size() + 1];
	wcscpy(r, w.c_str());
	return r;
}

char* Report::wchar2char(const wchar_t* ws)
{
	std::string s = ucs2ToUtf8(ws ? ws : L"");
	char* r = new char[s.size() + 1];
	::strcpy(r, s.c_str());
	return r;
}

std::wstring Report::s2ws(const std::string& s) { return utf8ToUcs2(s); }
std::string Report::ws2s(const std::wstring& s) { return ucs2ToUtf8(s); }

UniMode Report::getEncoding(HWND npp)
{
	HWND nppwnd = (npp == NULL ? nppData._nppHandle : npp);
	LRESULT bufferid = ::SendMessage(nppwnd, NPPM_GETCURRENTBUFFERID, 0, 0);
	return UniMode(::SendMessage(nppwnd, NPPM_GETBUFFERENCODING, bufferid, 0));
}

UniMode Report::getEncoding(const wchar_t* encodingName)
{
	if (encodingName && CStringW(encodingName).Left(4).CompareNoCase(L"iso-") == 0) return UniMode::uni8Bit;
	return UniMode::uniCookie;
}

void Report::setEncoding(UniMode encoding, HWND npp)
{
	HWND nppwnd = (npp == NULL ? nppData._nppHandle : npp);
	LRESULT bufferid = ::SendMessage(nppwnd, NPPM_GETCURRENTBUFFERID, 0, 0);
	::SendMessage(nppwnd, NPPM_SETBUFFERENCODING, bufferid, (int)encoding);
	switch (encoding) {
		case UniMode::uni8Bit: ::SendMessage(nppData._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FORMAT_ANSI); break;
		case UniMode::uniCookie: ::SendMessage(nppData._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FORMAT_AS_UTF_8); break;
		case UniMode::uniUTF8: ::SendMessage(nppData._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FORMAT_UTF_8); break;
		case UniMode::uni16BE: ::SendMessage(nppData._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FORMAT_UTF_16BE); break;
		case UniMode::uni16LE: ::SendMessage(nppData._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FORMAT_UTF_16LE); break;
		default: ::SendMessage(nppData._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FORMAT_ANSI); break;
	}
}

std::string Report::castChar(std::wstring text, UniMode) { return ucs2ToUtf8(text); }
wchar_t* Report::castChar(const char* orig, UniMode) { return char2wchar(orig); }
char* Report::castWChar(const wchar_t* orig, UniMode) { return wchar2char(orig); }

void Report::appendToStdString(std::wstring* dest, const char* source, UniMode)
{
	*dest += utf8ToUcs2(source ? source : "(null)");
}

void Report::appendToCString(CStringW* dest, const char* source, UniMode)
{
	*dest += utf8ToUcs2(source ? source : "(null)");
}

std::wstring Report::utf8ToUcs2(const std::string& utf8Str)
{
	return CStringW::fromUtf8(utf8Str.c_str());
}

std::string Report::ucs2ToUtf8(const std::wstring& ucs2Str)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(ucs2Str.c_str()), static_cast<glong>(ucs2Str.size()),
			nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}
