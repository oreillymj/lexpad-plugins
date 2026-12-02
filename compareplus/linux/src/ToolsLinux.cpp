/*
 * ComparePlus for Notepad++ for Linux: GTK versions of the Windows-only helpers in Tools.cpp
 * (clipboard, file dialogs, dialog text/font helpers) and a system library finder used to load
 * libgit2 and libsqlite3 instead of the git2.dll / sqlite3.dll shipped with the Windows plugin.
 * This program is free software; you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation; either version 3 of the
 * License, or (at your option) any later version.
 */
#include "Tools.h"
#include <gtk/gtk.h>
#include <dirent.h>
#include <algorithm>
#include <string>
#include <vector>

namespace {
std::string u8(const wchar_t* w)
{
	if (!w) return {};
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

std::wstring wide(const char* s)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s ? s : "", -1, &n);
	std::wstring r(reinterpret_cast<wchar_t*>(u), static_cast<size_t>(n));
	g_free(u);
	return r;
}

// Adds Windows-style filters ("Patch files", "*.diff;*.patch") to a GTK file chooser
void addFilters(GtkFileChooser* fc, const COMDLG_FILTERSPEC* filters, UINT count)
{
	for (UINT i = 0; filters && i < count; ++i) {
		GtkFileFilter* f = gtk_file_filter_new();
		gtk_file_filter_set_name(f, u8(filters[i].pszName).c_str());
		gchar** pats = g_strsplit(u8(filters[i].pszSpec).c_str(), ";", -1);
		for (gchar** p = pats; *p; ++p) {
			g_strstrip(*p);
			if (!**p) continue;
			gtk_file_filter_add_pattern(f, g_strcmp0(*p, "*.*") == 0 ? "*" : *p);
		}
		g_strfreev(pats);
		gtk_file_chooser_add_filter(fc, f);
	}
}

std::wstring runChooser(HWND hWnd, const wchar_t* title, const COMDLG_FILTERSPEC* filters, UINT filtersSize,
		const wchar_t* defaultExt, bool save)
{
	GtkWidget* dlg = gtk_file_chooser_dialog_new(title ? u8(title).c_str() : (save ? "Save" : "Open"),
			hWnd ? GTK_WINDOW(hWnd) : nullptr, save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN,
			"_Cancel", GTK_RESPONSE_CANCEL, save ? "_Save" : "_Open", GTK_RESPONSE_ACCEPT, NULL);
	GtkFileChooser* fc = GTK_FILE_CHOOSER(dlg);
	gtk_file_chooser_set_local_only(fc, TRUE);
	if (save) gtk_file_chooser_set_do_overwrite_confirmation(fc, TRUE);
	addFilters(fc, filters, filtersSize);

	std::wstring fn;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
		gchar* f = gtk_file_chooser_get_filename(fc);
		if (f) {
			std::string path = f;
			g_free(f);
			// Like IFileDialog::SetDefaultExtension: add it when the typed name has none
			if (save && defaultExt && *defaultExt) {
				const std::string base = path.substr(path.find_last_of('/') + 1);
				if (base.find('.') == std::string::npos)
					path += "." + u8(defaultExt);
			}
			fn = wide(path.c_str());
		}
	}
	gtk_widget_destroy(dlg);
	return fn;
}

// "libgit2.so.1.9" -> version numbers after ".so." for comparison
std::vector<int> soVersion(const std::string& name, size_t baseLen)
{
	std::vector<int> v;
	const char* p = name.c_str() + baseLen;
	while (*p == '.') {
		++p;
		v.push_back(atoi(p));
		while (*p >= '0' && *p <= '9') ++p;
	}
	return v;
}
}

std::vector<wchar_t> getFromClipboard(bool addLeadingNewLine)
{
	std::vector<wchar_t> content;
	gchar* text = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
	if (!text)
		return content;
	const std::wstring w = wide(text);
	g_free(text);
	if (addLeadingNewLine)
		content.push_back(L'\n'); // Needed for selections alignment after comparing
	content.insert(content.end(), w.begin(), w.end());
	content.push_back(L'\0');
	return content;
}

bool setToClipboard(const std::vector<wchar_t>& txt)
{
	if (txt.empty())
		return true;
	const std::wstring w(txt.data(), std::find(txt.begin(), txt.end(), L'\0') - txt.begin());
	const std::string s = u8(w.c_str());
	GtkClipboard* cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
	gtk_clipboard_set_text(cb, s.c_str(), static_cast<gint>(s.size()));
	gtk_clipboard_store(cb);
	return true;
}

// The Win32 dialogs that needed these are GTK dialogs on Linux, which size themselves.
void updateDlgCtrlTxt(HWND, int, const wchar_t*, bool) {}
HFONT createFontFromSystemDefault(SysFont, int, bool) { return nullptr; }

std::wstring OpenFileDialogCID(HWND hWnd, const wchar_t* title, const COMDLG_FILTERSPEC* filters, UINT filtersSize,
	const wchar_t* defaultExt)
{
	return runChooser(hWnd, title, filters, filtersSize, defaultExt, false);
}

std::wstring SaveFileDialogCID(HWND hWnd, const wchar_t* title, const COMDLG_FILTERSPEC* filters, UINT filtersSize,
	const wchar_t* defaultExt)
{
	return runChooser(hWnd, title, filters, filtersSize, defaultExt, true);
}

std::wstring findSystemLibrary(const char* baseName)
{
	static const char* const dirs[] = {
		"/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu", "/usr/lib64", "/usr/lib",
		"/lib/x86_64-linux-gnu", "/lib/aarch64-linux-gnu", "/lib64", "/usr/local/lib",
	};
	const std::string base = baseName;
	std::string best;
	std::vector<int> bestVer;
	for (const char* d : dirs) {
		DIR* dir = opendir(d);
		if (!dir) continue;
		while (dirent* e = readdir(dir)) {
			const std::string n = e->d_name;
			if (n.compare(0, base.size(), base) != 0 || (n.size() > base.size() && n[base.size()] != '.'))
				continue;
			const std::vector<int> v = soVersion(n, base.size());
			if (best.empty() || v > bestVer) {
				best = std::string(d) + "/" + n;
				bestVer = v;
			}
		}
		closedir(dir);
		if (!best.empty()) break;   // first directory that has it wins (the native arch dir)
	}
	return wide(best.c_str());
}
