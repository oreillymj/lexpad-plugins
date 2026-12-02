/*
 * ComparePlus for Notepad++ for Linux: SVN diff reads .svn/wc.db through SQLite's UTF-16 API
 * (sqlite3_open16, sqlite3_prepare16_v2, sqlite3_column_text16) with wchar_t strings, which are
 * UTF-16 on Windows but UTF-32 on Linux. SqliteHelper.cpp resolves its entry points through
 * sqliteProc() instead of GetProcAddress(); for those three it returns wrappers that convert
 * between wchar_t and UTF-8 and call the UTF-8 functions.
 */
#pragma once

#include <windows.h>
#include <glib.h>
#include <string>

namespace sqlite_linux {
typedef int (*POPEN)(const char*, void**);
typedef int (*PPREPARE)(void*, const char*, int, void**, const char**);
typedef const unsigned char* (*PCOLTEXT)(void*, int);

inline POPEN& open_fn() { static POPEN f = nullptr; return f; }
inline PPREPARE& prepare_fn() { static PPREPARE f = nullptr; return f; }
inline PCOLTEXT& coltext_fn() { static PCOLTEXT f = nullptr; return f; }

inline std::string utf8(const void* w)
{
	gchar* s = g_ucs4_to_utf8(static_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

inline int open16(const void* filename, void** db)
{
	return open_fn()(utf8(filename).c_str(), db);
}

inline int prepare16_v2(void* db, const void* sql, int, void** stmt, const char** tail)
{
	return prepare_fn()(db, utf8(sql).c_str(), -1, stmt, tail);
}

inline const void* column_text16(void* stmt, int col)
{
	static thread_local std::wstring buf;
	const unsigned char* t = coltext_fn()(stmt, col);
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(t ? reinterpret_cast<const char*>(t) : "", -1, &n);
	buf.assign(reinterpret_cast<wchar_t*>(u), static_cast<size_t>(n));
	g_free(u);
	return buf.c_str();
}
}

inline FARPROC sqliteProc(HMODULE lib, const char* name)
{
	using namespace sqlite_linux;
	const std::string n = name;
	if (n == "sqlite3_open16") {
		open_fn() = reinterpret_cast<POPEN>(GetProcAddress(lib, "sqlite3_open"));
		return open_fn() ? reinterpret_cast<FARPROC>(&open16) : nullptr;
	}
	if (n == "sqlite3_prepare16_v2") {
		prepare_fn() = reinterpret_cast<PPREPARE>(GetProcAddress(lib, "sqlite3_prepare_v2"));
		return prepare_fn() ? reinterpret_cast<FARPROC>(&prepare16_v2) : nullptr;
	}
	if (n == "sqlite3_column_text16") {
		coltext_fn() = reinterpret_cast<PCOLTEXT>(GetProcAddress(lib, "sqlite3_column_text"));
		return coltext_fn() ? reinterpret_cast<FARPROC>(&column_text16) : nullptr;
	}
	return GetProcAddress(lib, name);
}
