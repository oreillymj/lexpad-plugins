// XML Tools for Notepad++ for Linux: the Report helper class (messages, log, string conversion)
// with the same interface as upstream minus the COM BSTR/VARIANT helpers.
// Differences on Linux: wchar_t is UTF-32, the editor's Scintilla buffers are always UTF-8 (so the
// char <-> wchar_t casts are UTF-8 whatever the file encoding), and Windows-style wide printf
// formats ("%s" = wide string) are translated to their glibc spelling ("%ls").
#pragma once

#include "StdAfx.h"
#include <sstream>
#include <algorithm>
#include <string>

// from NPP source "Parameters.h"
enum class UniMode {uni8Bit=0, uniUTF8=1, uni16BE=2, uni16LE=3, uniCookie=4, uni7Bit=5, uni16BE_NoBOM=6, uni16LE_NoBOM=7, uniEnd};

class Report
{
public:
	Report() {}
	virtual ~Report() {}

	static void _printf_err(const wchar_t* s, ...);
	static void _printf_inf(const wchar_t* s, ...);
	static void _printf_inf(const std::wstring& ws);
	static void _printf_inf(const std::string& s);
	static void _printf_err(const std::wstring& ws);
	static void _printf_err(const std::string& s);

	static void _fprintf_err(void* ctx, const wchar_t* s, ...);
	static void _fprintf_inf(void* ctx, const wchar_t* s, ...);

	static void clearLog();
	static std::wstring getLog();

	static void registerError(const char* s);
	static void registerWarn(const char* s);
	static void registerMessage(const char* s);

	static void registerError(const wchar_t* s);
	static void registerWarn(const wchar_t* s);
	static void registerMessage(const wchar_t* s);

	#define _printf _printf_inf

	static std::wstring str_format(const wchar_t* s, ...);
	static std::string str_format(const char* s, ...);
	static CStringW cstring(const wchar_t* s, ...);

	static void strcpy(char* dest, const wchar_t* src);
	static void strcpy(char* dest, std::wstring& src);
	static void strcpy(wchar_t* dest, const wchar_t* src);
	static void strcpy(wchar_t* dest, std::wstring& src);

	static std::string to_lowercase(std::string text);
	static bool ends_with(std::string const& text, std::string const& suffix);

	static std::string narrow(const std::wstring& ws);
	static std::wstring widen(const char* s);
	static std::wstring widen(const std::string& s);

	static std::string trimleft(const std::string& s);
	static std::string trimright(const std::string& s);
	static std::string trim(const std::string& s);

	static std::wstring wtrimleft(const std::wstring& s);
	static std::wstring wtrimright(const std::wstring& s);
	static std::wstring wtrim(const std::wstring& s);

	static wchar_t* char2wchar(const char* s);
	static char* wchar2char(const wchar_t* ws);
	static std::wstring s2ws(const std::string& s);
	static std::string ws2s(const std::wstring& s);

	static UniMode getEncoding(HWND npp = NULL);
	static UniMode getEncoding(const wchar_t* encodingName);
	static void setEncoding(UniMode encoding, HWND npp = NULL);

	static std::string castChar(std::wstring text, UniMode encoding = UniMode::uniEnd);
	static wchar_t* castChar(const char* orig, UniMode encoding = UniMode::uniEnd);
	static char* castWChar(const wchar_t* orig, UniMode encoding = UniMode::uniEnd);
	static void appendToStdString(std::wstring* dest, const char* source, UniMode encoding);
	static void appendToCString(CStringW* dest, const char* source, UniMode encoding);

	static std::wstring utf8ToUcs2(const std::string& utf8Str);
	static std::string ucs2ToUtf8(const std::wstring& ucs2Str);

	// Windows wide printf format -> glibc ("%s" -> "%ls", "%S" -> "%s", "%c" -> "%lc")
	static std::wstring wideFormat(const wchar_t* fmt);
	// Windows narrow printf format -> glibc ("%S" -> "%ls")
	static std::string narrowFormat(const char* fmt);
};
