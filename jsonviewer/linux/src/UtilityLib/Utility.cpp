// JSON Viewer for Notepad++ for Linux: the CUtility helpers that the shared JSON Viewer code uses
// (file-system helpers via GLib). Win32-only helpers (tooltips, edit controls...) are not needed by
// the GTK user interface and are not built.
#include "Utility.h"
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <shlobj.h>

namespace {
std::string u8(const std::wstring& w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w.c_str()), static_cast<glong>(w.size()), nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	for (char& c : r)
		if (c == '\\') c = '/';
	return r;
}

std::wstring wide(const std::string& s)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s.c_str(), static_cast<glong>(s.size()), &n);
	std::wstring r(reinterpret_cast<wchar_t*>(u), static_cast<size_t>(n));
	g_free(u);
	return r;
}
}

bool CUtility::DirExist(const std::wstring& dirPath)
{
	return g_file_test(u8(dirPath).c_str(), G_FILE_TEST_IS_DIR);
}

bool CUtility::FileExist(const std::wstring& filePath)
{
	return g_file_test(u8(filePath).c_str(), G_FILE_TEST_IS_REGULAR);
}

long CUtility::FileSize(const std::wstring& filePath)
{
	GStatBuf st;
	return g_stat(u8(filePath).c_str(), &st) == 0 ? static_cast<long>(st.st_size) : -1;
}

bool CUtility::CreateDir(const std::wstring& dirPath)
{
	return g_mkdir_with_parents(u8(dirPath).c_str(), 0700) == 0;
}

auto CUtility::GetFileName(const std::wstring& fullPath, bool withExtension) -> std::wstring
{
	gchar* b = g_path_get_basename(u8(fullPath).c_str());
	std::string name = b;
	g_free(b);
	if (!withExtension) {
		size_t dot = name.rfind('.');
		if (dot != std::string::npos) name.erase(dot);
	}
	return wide(name);
}

auto CUtility::GetFileExtension(const std::wstring& fileName) -> std::wstring
{
	size_t dot = fileName.rfind(L'.');
	return dot == std::wstring::npos ? std::wstring() : fileName.substr(dot);
}

auto CUtility::GetSpecialFolderLocation(int folderKind) -> std::wstring
{
	switch (folderKind) {
	case CSIDL_APPDATA: case CSIDL_LOCAL_APPDATA: return wide(g_get_user_config_dir());
	default: return wide(g_get_home_dir());
	}
}

bool CUtility::IsNumber(const std::wstring& str)
{
	if (str.empty()) return false;
	for (wchar_t c : str)
		if (c < L'0' || c > L'9') return false;
	return true;
}

auto CUtility::GetNumber(const std::wstring& str) -> std::optional<int>
{
	if (!IsNumber(str)) return std::nullopt;
	return static_cast<int>(wcstol(str.c_str(), nullptr, 10));
}
