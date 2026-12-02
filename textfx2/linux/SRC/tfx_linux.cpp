// TextFX2 for Notepad++ for Linux: Win32 memory-handle and clipboard stand-ins (GTK clipboard).
// The clipboard holds UTF-8 text (CF_TEXT); CF_UNICODETEXT is reported as unavailable so TextFX
// uses its byte-oriented paths (Windows' UTF-16 wchar_t layout does not apply here). The
// rectangular-selection marker format is remembered for the text TextFX itself put there.
#include "linux_prelude.h"
#include <gtk/gtk.h>
#include <string>
#include <vector>
#include <cstring>
#include <ctime>

extern "C" {

// ---------------------------------------------------------------- GlobalAlloc family
struct GHdr { size_t size; size_t pad; };

HGLOBAL GlobalAlloc(UINT flags, SIZE_T n)
{
	GHdr* h = static_cast<GHdr*>(calloc(1, sizeof(GHdr) + (n ? n : 1)));
	if (!h) return NULL;
	h->size = n;
	return h + 1;
}

HGLOBAL GlobalReAlloc(HGLOBAL mem, SIZE_T n, UINT)
{
	if (!mem) return GlobalAlloc(0, n);
	GHdr* h = static_cast<GHdr*>(mem) - 1;
	size_t old = h->size;
	GHdr* nh = static_cast<GHdr*>(realloc(h, sizeof(GHdr) + (n ? n : 1)));
	if (!nh) return NULL;
	if (n > old) memset(reinterpret_cast<char*>(nh + 1) + old, 0, n - old);
	nh->size = n;
	return nh + 1;
}

LPVOID GlobalLock(HGLOBAL mem) { return mem; }
BOOL GlobalUnlock(HGLOBAL) { return TRUE; }
SIZE_T GlobalSize(HGLOBAL mem) { return mem ? (static_cast<GHdr*>(mem) - 1)->size : 0; }
HGLOBAL GlobalFree(HGLOBAL mem)
{
	if (mem) free(static_cast<GHdr*>(mem) - 1);
	return NULL;
}

// ---------------------------------------------------------------- clipboard
namespace {
std::string g_pendingText;
bool g_pendingSet = false, g_pendingColumn = false;
std::string g_columnText;             // text that was copied as a rectangular selection
bool g_columnValid = false;
std::vector<HGLOBAL> g_handedOut;     // GetClipboardData results, owned by the "clipboard"
std::vector<std::string> g_formatNames;

std::string currentText()
{
	gchar* t = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
	std::string s = t ? t : "";
	g_free(t);
	return s;
}

std::string wideToUtf8(const wchar_t* w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}
}

UINT RegisterClipboardFormatA(LPCSTR name)
{
	std::string n = name ? name : "";
	for (size_t i = 0; i < g_formatNames.size(); ++i)
		if (g_formatNames[i] == n) return 0xC000 + (UINT)i;
	g_formatNames.push_back(n);
	return 0xC000 + (UINT)(g_formatNames.size() - 1);
}

int GetClipboardFormatNameA(UINT fmt, LPSTR buf, int max)
{
	if (fmt < 0xC000 || fmt - 0xC000 >= g_formatNames.size() || !buf || max <= 0) return 0;
	snprintf(buf, (size_t)max, "%s", g_formatNames[fmt - 0xC000].c_str());
	return (int)strlen(buf);
}

BOOL OpenClipboard(HWND) { return TRUE; }

BOOL EmptyClipboard()
{
	g_pendingText.clear();
	g_pendingSet = g_pendingColumn = false;
	return TRUE;
}

HANDLE SetClipboardData(UINT fmt, HANDLE h)
{
	if (fmt == CF_TEXT && h) {
		g_pendingText = static_cast<const char*>(h);
		g_pendingSet = true;
	}
	else if (fmt == CF_UNICODETEXT && h && !g_pendingSet) {
		g_pendingText = wideToUtf8(static_cast<const wchar_t*>(h));
		g_pendingSet = true;
	}
	else if (fmt >= 0xC000) {
		g_pendingColumn = true;
	}
	if (h) GlobalFree(h);   // the clipboard owns the memory now
	return h;
}

BOOL CloseClipboard()
{
	if (g_pendingSet) {
		GtkClipboard* cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
		gtk_clipboard_set_text(cb, g_pendingText.c_str(), (gint)g_pendingText.size());
		gtk_clipboard_store(cb);
		g_columnValid = g_pendingColumn;
		g_columnText = g_pendingColumn ? g_pendingText : std::string();
		g_pendingSet = g_pendingColumn = false;
		g_pendingText.clear();
	}
	for (HGLOBAL h : g_handedOut) GlobalFree(h);
	g_handedOut.clear();
	return TRUE;
}

BOOL IsClipboardFormatAvailable(UINT fmt)
{
	if (fmt == CF_TEXT || fmt == CF_OEMTEXT)
		return gtk_clipboard_wait_is_text_available(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
	if (fmt >= 0xC000) return g_columnValid && currentText() == g_columnText;
	return FALSE;   // CF_UNICODETEXT: see above
}

HANDLE GetClipboardData(UINT fmt)
{
	if (fmt != CF_TEXT && fmt != CF_OEMTEXT) return NULL;
	std::string s = currentText();
	HGLOBAL h = GlobalAlloc(0, s.size() + 1);
	if (!h) return NULL;
	memcpy(h, s.c_str(), s.size() + 1);
	g_handedOut.push_back(h);
	return h;
}

int CountClipboardFormats() { return IsClipboardFormatAvailable(CF_TEXT) ? 1 : 0; }
UINT EnumClipboardFormats(UINT fmt) { return (fmt == 0 && IsClipboardFormatAvailable(CF_TEXT)) ? CF_TEXT : 0; }

// ---------------------------------------------------------------- misc
SHORT GetAsyncKeyState(int vk)
{
	if (vk == VK_CAPITAL) {
		GdkDisplay* d = gdk_display_get_default();
		GdkKeymap* km = d ? gdk_keymap_get_for_display(d) : nullptr;
		return (km && gdk_keymap_get_caps_lock_state(km)) ? (SHORT)0x8000 : 0;
	}
	return 0;
}


void GetLocalTime(LPSYSTEMTIME st)
{
	GDateTime* now = g_date_time_new_now_local();
	st->wYear = (WORD)g_date_time_get_year(now);
	st->wMonth = (WORD)g_date_time_get_month(now);
	st->wDayOfWeek = (WORD)(g_date_time_get_day_of_week(now) % 7);
	st->wDay = (WORD)g_date_time_get_day_of_month(now);
	st->wHour = (WORD)g_date_time_get_hour(now);
	st->wMinute = (WORD)g_date_time_get_minute(now);
	st->wSecond = (WORD)g_date_time_get_second(now);
	st->wMilliseconds = (WORD)(g_date_time_get_microsecond(now) / 1000);
	g_date_time_unref(now);
}

// Short/long date and time in the user's locale (strftime %x / %c style)
static int formatTime(const SYSTEMTIME* st, const char* fmt, LPSTR out, int max)
{
	SYSTEMTIME now;
	if (!st) { GetLocalTime(&now); st = &now; }
	struct tm t = {};
	t.tm_year = st->wYear - 1900; t.tm_mon = st->wMonth - 1; t.tm_mday = st->wDay;
	t.tm_hour = st->wHour; t.tm_min = st->wMinute; t.tm_sec = st->wSecond; t.tm_wday = st->wDayOfWeek;
	char buf[256];
	size_t n = strftime(buf, sizeof(buf), fmt, &t);
	if (!out || max <= 0) return (int)n + 1;
	snprintf(out, (size_t)max, "%s", buf);
	return (int)strlen(out) + 1;
}

int GetDateFormatA(LCID, DWORD flags, const SYSTEMTIME* st, LPCSTR, LPSTR out, int max)
{
	return formatTime(st, (flags & DATE_LONGDATE) ? "%A, %d %B %Y" : "%x", out, max);
}

int GetTimeFormatA(LCID, DWORD flags, const SYSTEMTIME* st, LPCSTR, LPSTR out, int max)
{
	return formatTime(st, (flags & TIME_NOSECONDS) ? "%H:%M" : "%X", out, max);
}

}  // extern "C"

// ---------------------------------------------------------------- ANSI ("A") wrappers: strings are UTF-8
namespace {
std::wstring W8(const char* s)
{
	if (!s) return std::wstring();
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s, -1, &n);
	std::wstring r(reinterpret_cast<wchar_t*>(u), (size_t)n);
	g_free(u);
	return r;
}
std::string U8(const wchar_t* w)
{
	if (!w) return std::string();
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}
int g_dummyMapping;
}

extern "C" {
DWORD GetModuleFileNameA(HMODULE mod, LPSTR buf, DWORD size)
{
	wchar_t w[MAX_PATH] = { 0 };
	GetModuleFileNameW(mod, w, MAX_PATH);
	std::string s = U8(w);
	if (!buf || !size) return 0;
	snprintf(buf, size, "%s", s.c_str());
	return (DWORD)strlen(buf);
}
HANDLE CreateFileA(LPCSTR path, DWORD access, DWORD share, void* sa, DWORD disposition, DWORD flags, HANDLE tmpl)
{
	return CreateFileW(W8(path).c_str(), access, share, (SECURITY_ATTRIBUTES*)sa, disposition, flags, tmpl);
}
BOOL DeleteFileA(LPCSTR path) { return DeleteFileW(W8(path).c_str()); }
HINSTANCE ShellExecuteA(HWND h, LPCSTR verb, LPCSTR file, LPCSTR params, LPCSTR dir, int show)
{
	return ShellExecuteW(h, W8(verb).c_str(), W8(file).c_str(), params ? W8(params).c_str() : NULL, dir ? W8(dir).c_str() : NULL, show);
}
UINT GetPrivateProfileIntA(LPCSTR section, LPCSTR key, INT def, LPCSTR file)
{
	return GetPrivateProfileIntW(W8(section).c_str(), W8(key).c_str(), def, W8(file).c_str());
}
DWORD GetPrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR def, LPSTR out, DWORD size, LPCSTR file)
{
	std::vector<wchar_t> w(size ? size : 1);
	GetPrivateProfileStringW(W8(section).c_str(), key ? W8(key).c_str() : NULL, W8(def).c_str(), w.data(), (DWORD)w.size(), W8(file).c_str());
	std::string s = U8(w.data());
	if (!out || !size) return 0;
	snprintf(out, size, "%s", s.c_str());
	return (DWORD)strlen(out);
}
BOOL WritePrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value, LPCSTR file)
{
	return WritePrivateProfileStringW(W8(section).c_str(), key ? W8(key).c_str() : NULL, value ? W8(value).c_str() : NULL, W8(file).c_str());
}
DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR buf, DWORD size)
{
	const char* v = name ? getenv(name) : NULL;
	if (!v) return 0;
	DWORD need = (DWORD)strlen(v) + 1;
	if (!buf || size < need) return need;
	memcpy(buf, v, need);
	return need - 1;
}
HANDLE FindFirstFileA(LPCSTR path, WIN32_FIND_DATAA* data)
{
	if (!path || !g_file_test(path, G_FILE_TEST_EXISTS)) return INVALID_HANDLE_VALUE;
	if (data) {
		memset(data, 0, sizeof(*data));
		gchar* b = g_path_get_basename(path);
		snprintf(data->cFileName, sizeof(data->cFileName), "%s", b);
		g_free(b);
		data->dwFileAttributes = g_file_test(path, G_FILE_TEST_IS_DIR) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
	}
	return (HANDLE)&g_dummyMapping;
}
BOOL FindClose(HANDLE) { return TRUE; }
BOOL GetVersionExA(OSVERSIONINFOA* v)
{
	// reported as a non-NT platform: TextFX then always puts UTF-8 text (CF_TEXT) on the clipboard
	if (v) { v->dwMajorVersion = 10; v->dwMinorVersion = 0; v->dwPlatformId = VER_PLATFORM_WIN32_WINDOWS; }
	return TRUE;
}
HANDLE CreateFileMappingA(HANDLE, void*, DWORD, DWORD, DWORD, LPCSTR) { return (HANDLE)&g_dummyMapping; }
DWORD GetLastError(void) { return 0; }
HRESULT SHGetSpecialFolderLocation(HWND, int, LPITEMIDLIST* pidl) { if (pidl) *pidl = NULL; return (HRESULT)0x80004005L; }
BOOL SHGetPathFromIDListA(LPCITEMIDLIST, LPSTR path) { if (path) *path = 0; return FALSE; }
char* itoa(int value, char* str, int radix)
{
	char tmp[40];
	unsigned v = (radix == 10 && value < 0) ? (unsigned)(-(long long)value) : (unsigned)value;
	int i = 0;
	do { int d = (int)(v % (unsigned)radix); tmp[i++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= (unsigned)radix; } while (v);
	char* p = str;
	if (radix == 10 && value < 0) *p++ = '-';
	while (i) *p++ = tmp[--i];
	*p = 0;
	return str;
}
}

// ---------------------------------------------------------------- menus, folders, shutdown
#include <npp_linux.h>
#include "PluginInterface.h"


extern "C" FuncItem* getFuncsArray(int* nbF);
extern "C" void iniSaveSettings(BOOL save);
extern "C" void AddToTempsList(const char* szName);
extern NppData g_nppData;

namespace {
// FuncItem as laid out by the plugin's PluginInterface.h (NPP_UNICODE build)
struct TfxItem { wchar_t _itemName[64]; void (*_pFunc)(); int _cmdID; bool _init2Check; void* _pShKey; };

const wchar_t* submenuFor(wchar_t prefix)
{
	switch (prefix) {
		case L'Q': return L"TextFX Quick";
		case L'E': return L"TextFX Edit";
		case L'C': return L"TextFX Convert";
		case L'I': return L"TextFX Insert";
		case L'T': return L"TextFX Tools";
		case L'V': return L"TextFX Viz";
		case L'W': return L"TextFX Viz Settings";
		case L'S': return L"TextFX Settings";
		default: return nullptr;
	}
}

// Settings that need Windows window subclassing or the Win32 menu bar
bool linuxHidden(const std::wstring& label)
{
	return label == L"+Viz Capture Keyboard Ctrl-C,X,V" || label == L"+Disable Subclassing && advanced features" ||
		label == L"+Move quick menus out of 'Plugins' menu" || label == L"+Ctrl-D also dups marked text";
}

std::string g_cfgDir;   // <plugins config dir>/TextFX2 (UTF-8)

const std::string& cfgDir()
{
	if (g_cfgDir.empty()) {
		wchar_t w[MAX_PATH] = { 0 };
		if (g_nppData._nppHandle) SendMessageW(g_nppData._nppHandle, NPPM_GETPLUGINSCONFIGDIR, MAX_PATH, (LPARAM)w);
		std::string base = U8(w);
		if (base.empty()) base = (g_getenv("NPP_HOME") && *g_getenv("NPP_HOME") ? std::string(g_getenv("NPP_HOME")) : std::string(g_get_home_dir()) + "/.notepadpp-linux") + "/plugins/config";
		g_cfgDir = base + "/TextFX2";
	}
	return g_cfgDir;
}
}

// Called at NPPN_READY: TextFX's "X:Label" items go into "TextFX <X>" submenus like on Windows
// (where TextFX rebuilt Notepad++'s menu bar); items without a prefix go into "TextFX Characters".
extern "C" void tfxLinuxBuildMenu()
{
	int n = 0;
	TfxItem* items = reinterpret_cast<TfxItem*>(getFuncsArray(&n));
	HWND npp = g_nppData._nppHandle;
	for (int i = 0; i < n; ++i) {
		std::wstring name = items[i]._itemName;
		const wchar_t* sub = L"TextFX Characters";
		if (name.size() >= 2 && name[1] == L':') {
			if (name[0] == L'!' || !(sub = submenuFor(name[0]))) {
				SendMessageW(npp, NPPM_LINUX_MENUITEM, (WPARAM)items[i]._cmdID, (LPARAM)L"");
				continue;
			}
			name = name.substr(2);
		}
		if (name == L"-") {
			SendMessageW(npp, NPPM_LINUX_MENUITEM, (WPARAM)items[i]._cmdID, (LPARAM)L"");
			SendMessageW(npp, NPPM_LINUX_MENUITEM, 0, (LPARAM)(std::wstring(sub) + L"|-").c_str());
			continue;
		}
		if (linuxHidden(name)) {
			SendMessageW(npp, NPPM_LINUX_MENUITEM, (WPARAM)items[i]._cmdID, (LPARAM)L"");
			continue;
		}
		if (!name.empty() && name[0] == L'+') name = name.substr(1);   // "+": a check item
		SendMessageW(npp, NPPM_LINUX_MENUITEM, (WPARAM)items[i]._cmdID, (LPARAM)(std::wstring(sub) + L"|" + name).c_str());
	}
}

extern "C" void tfxLinuxShutdown()
{
	iniSaveSettings(TRUE);
}

// Linux replacement for TextFX's NPPGetSpecialFolderLocationarm: the settings file is
// <plugins config dir>/TextFX2.ini, temporary and data files live in <plugins config dir>/TextFX2.
extern "C" unsigned NPPGetSpecialFolderLocationarm(int nFolder, const char* szName, char** pszFolder, unsigned* puFolderSz,
		unsigned* puFolderLen, const char* szAppend)
{
	std::string path;
	switch (nFolder & 0xFF) {
		case 0xFA: path = cfgDir() + ".ini"; break;                                  // CSIDLX_TEXTFXINIFILE
		case 0xFB: path = cfgDir(); if (szAppend) AddToTempsList(szAppend); break;   // CSIDLX_TEXTFXTEMP
		case 0xFE: path = cfgDir(); break;                                           // CSIDLX_TEXTFXDATA
		default: break;
	}
	if (!path.empty() && (nFolder & 0xFF) != 0xFA) g_mkdir_with_parents(path.c_str(), 0700);
	if (!path.empty() && szAppend && *szAppend) {
		std::string a = szAppend;
		for (char& c : a) if (c == 0x5C) c = '/';   // backslash
		if (a[0] != '/') path += '/';
		path += a;
	}
	if (path.empty()) {
		if (*pszFolder) (*pszFolder)[0] = '\0';
		if (puFolderLen) *puFolderLen = 0;
		return 0;
	}
	if (!*pszFolder || *puFolderSz < path.size() + 1) {
		char* nb = static_cast<char*>(realloc(*pszFolder, path.size() + 1));
		if (!nb) { free(*pszFolder); *pszFolder = NULL; *puFolderSz = 0; if (puFolderLen) *puFolderLen = 0; return 0; }
		*pszFolder = nb;
		*puFolderSz = (unsigned)(path.size() + 1);
	}
	memcpy(*pszFolder, path.c_str(), path.size() + 1);
	if (puFolderLen) *puFolderLen = (unsigned)path.size();
	return (unsigned)path.size();
}

// Path of TextFX2.ini (used by tfx_encode.cpp to remember the Base64 options)
extern "C" const char* tfxLinuxIniPath()
{
	static std::string p;
	p = cfgDir() + ".ini";
	return p.c_str();
}
