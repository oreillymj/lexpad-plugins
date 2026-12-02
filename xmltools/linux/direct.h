// XML Tools for Notepad++ for Linux: the <direct.h> calls used to switch to the document's folder
// (so relative schema/stylesheet paths resolve), on top of POSIX getcwd/chdir.
#pragma once
#include <unistd.h>
#include <cstdlib>
#include <string>
#include <glib.h>

static inline int _getdrive() { return 0; }

// Like _wgetdcwd(drive, NULL, max): a malloc'ed wide copy of the current directory (free() it)
static inline wchar_t* _wgetdcwd(int, wchar_t*, int)
{
	gchar* cwd = g_get_current_dir();
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(cwd, -1, &n);
	g_free(cwd);
	wchar_t* r = static_cast<wchar_t*>(malloc((n + 1) * sizeof(wchar_t)));
	if (r) {
		for (glong i = 0; i < n; ++i) r[i] = static_cast<wchar_t>(u[i]);
		r[n] = 0;
	}
	g_free(u);
	return r;
}

static inline int _wchdir(const wchar_t* dir)
{
	if (!dir || !*dir) return -1;
	gchar* d = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(dir), -1, nullptr, nullptr, nullptr);
	int r = d ? chdir(d) : -1;
	g_free(d);
	return r;
}
