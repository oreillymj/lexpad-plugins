// FingerText for Notepad++ for Linux: the Win32 pieces declared in fingertext_linux.h.
#include "PluginDefinition.h"
#include <gtk/gtk.h>

extern NppData nppData;

namespace {

std::string utf8(const wchar_t* w)
{
	if (!w) return "";
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

// copies UTF-8 text into a wide buffer of `size` characters
int to_wide(const std::string& s, wchar_t* out, int size)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s.c_str(), -1, &n);
	if (!out || size <= 0) { g_free(u); return (int)n + 1; }
	int m = std::min<int>((int)n, size - 1);
	for (int i = 0; i < m; ++i) out[i] = (wchar_t)u[i];
	out[m] = 0;
	g_free(u);
	return m + 1;
}

GtkWindow* main_window()
{
	GtkWidget* w = static_cast<GtkWidget*>(nppData._nppHandle);
	if (w && GTK_IS_WIDGET(w) && GTK_IS_WINDOW(gtk_widget_get_toplevel(w))) return GTK_WINDOW(gtk_widget_get_toplevel(w));
	return nullptr;
}

GDateTime* to_datetime(const SYSTEMTIME* t)
{
	if (!t) return g_date_time_new_now_local();
	return g_date_time_new_local(t->wYear, t->wMonth, t->wDay, t->wHour, t->wMinute, t->wSecond);
}

std::string dt_format(GDateTime* dt, const char* f)
{
	gchar* s = g_date_time_format(dt, f);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

// a Windows date or time picture ("dddd, MMMM d, yyyy", "hh:mm tt"...), with 'quoted' text
std::string format_picture(GDateTime* dt, const std::string& pic, bool date)
{
	std::string out;
	for (size_t i = 0; i < pic.size();) {
		char c = pic[i];
		if (c == '\'') {
			size_t e = pic.find('\'', i + 1);
			if (e == std::string::npos) e = pic.size();
			if (e == i + 1) out += '\'';   // '' is a quote
			else out += pic.substr(i + 1, e - i - 1);
			i = e + 1;
			continue;
		}
		size_t n = 1;
		while (i + n < pic.size() && pic[i + n] == c) ++n;
		char buf[16];
		auto num = [&](int v, bool two) { snprintf(buf, sizeof buf, two ? "%02d" : "%d", v); out += buf; };
		if (date && c == 'd') {
			if (n == 1) num(g_date_time_get_day_of_month(dt), false);
			else if (n == 2) num(g_date_time_get_day_of_month(dt), true);
			else if (n == 3) out += dt_format(dt, "%a");
			else out += dt_format(dt, "%A");
		} else if (date && c == 'M') {
			if (n == 1) num(g_date_time_get_month(dt), false);
			else if (n == 2) num(g_date_time_get_month(dt), true);
			else if (n == 3) out += dt_format(dt, "%b");
			else out += dt_format(dt, "%B");
		} else if (date && c == 'y') {
			int y = g_date_time_get_year(dt);
			if (n == 1) num(y % 100, false);
			else if (n == 2) num(y % 100, true);
			else num(y, false);
		} else if (date && c == 'g') {
			out += "A.D.";
		} else if (!date && (c == 'h' || c == 'H')) {
			int h = g_date_time_get_hour(dt);
			if (c == 'h') { h %= 12; if (h == 0) h = 12; }
			num(h, n >= 2);
		} else if (!date && c == 'm') {
			num(g_date_time_get_minute(dt), n >= 2);
		} else if (!date && c == 's') {
			num(g_date_time_get_second(dt), n >= 2);
		} else if (!date && c == 't') {
			std::string ampm = g_date_time_get_hour(dt) < 12 ? "AM" : "PM";
			out += n == 1 ? ampm.substr(0, 1) : ampm;
		} else {
			out += pic.substr(i, n);
		}
		i += n;
	}
	return out;
}

}  // namespace

// ---------------------------------------------------------------- time and dates
void GetLocalTime(SYSTEMTIME* t)
{
	GDateTime* now = g_date_time_new_now_local();
	t->wYear = (WORD)g_date_time_get_year(now);
	t->wMonth = (WORD)g_date_time_get_month(now);
	t->wDayOfWeek = (WORD)(g_date_time_get_day_of_week(now) % 7);
	t->wDay = (WORD)g_date_time_get_day_of_month(now);
	t->wHour = (WORD)g_date_time_get_hour(now);
	t->wMinute = (WORD)g_date_time_get_minute(now);
	t->wSecond = (WORD)g_date_time_get_second(now);
	t->wMilliseconds = (WORD)(g_date_time_get_microsecond(now) / 1000);
	g_date_time_unref(now);
}

int GetDateFormatW(DWORD, DWORD flags, const SYSTEMTIME* t, const wchar_t* format, wchar_t* out, int size)
{
	GDateTime* dt = to_datetime(t);
	std::string s = format ? format_picture(dt, utf8(format), true) : dt_format(dt, (flags & DATE_LONGDATE) ? "%A, %e %B %Y" : "%x");
	g_date_time_unref(dt);
	return to_wide(s, out, size);
}

int GetTimeFormatW(DWORD, DWORD flags, const SYSTEMTIME* t, const wchar_t* format, wchar_t* out, int size)
{
	GDateTime* dt = to_datetime(t);
	std::string s = format ? format_picture(dt, utf8(format), false) : dt_format(dt, (flags & TIME_NOSECONDS) ? "%H:%M" : "%X");
	g_date_time_unref(dt);
	return to_wide(s, out, size);
}

// ---------------------------------------------------------------- open/save dialogs
static BOOL file_dialog(OPENFILENAMEW* ofn, bool save)
{
	if (!ofn || !ofn->lpstrFile) return FALSE;
	GtkWidget* d = gtk_file_chooser_dialog_new(ofn->lpstrTitle ? utf8(ofn->lpstrTitle).c_str() : (save ? "Save" : "Open"), main_window(),
	                                           save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN,
	                                           "_Cancel", GTK_RESPONSE_CANCEL, save ? "_Save" : "_Open", GTK_RESPONSE_ACCEPT, nullptr);
	if (save) gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
	// the filter list: "Name\0pattern;pattern\0...\0\0"
	std::string firstExt;
	if (const wchar_t* f = ofn->lpstrFilter) {
		while (*f) {
			std::string name = utf8(f);
			f += wcslen(f) + 1;
			if (!*f) break;
			std::string pats = utf8(f);
			f += wcslen(f) + 1;
			GtkFileFilter* ff = gtk_file_filter_new();
			gtk_file_filter_set_name(ff, name.c_str());
			gchar** v = g_strsplit(pats.c_str(), ";", -1);
			for (gchar** p = v; *p; ++p) {
				gtk_file_filter_add_pattern(ff, *p);
				if (firstExt.empty() && g_str_has_prefix(*p, "*.") && !strchr(*p + 2, '*')) firstExt = *p + 1;
			}
			g_strfreev(v);
			gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), ff);
		}
	}
	std::string initial = utf8(ofn->lpstrFile);
	std::string dir = ofn->lpstrInitialDir ? utf8(ofn->lpstrInitialDir) : "";
	if (dir.empty()) {
		const char* docs = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
		dir = docs && g_file_test(docs, G_FILE_TEST_IS_DIR) ? docs : g_get_home_dir();
	}
	if (!initial.empty() && g_path_is_absolute(initial.c_str())) {
		gchar* dn = g_path_get_dirname(initial.c_str());
		dir = dn;
		g_free(dn);
		gchar* bn = g_path_get_basename(initial.c_str());
		initial = bn;
		g_free(bn);
	}
	gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d), dir.c_str());
	if (save && !initial.empty()) gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), initial.c_str());
	BOOL ok = FALSE;
	if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
		gchar* fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
		if (fn) {
			std::string path = fn;
			g_free(fn);
			// as Windows with a default extension: a name without one gets the filter's
			if (save && ofn->lpstrDefExt && !firstExt.empty()) {
				gchar* bn = g_path_get_basename(path.c_str());
				if (!strchr(bn, '.')) path += firstExt;
				g_free(bn);
			}
			to_wide(path, ofn->lpstrFile, (int)ofn->nMaxFile);
			ok = TRUE;
		}
	}
	gtk_widget_destroy(d);
	return ok;
}

BOOL GetOpenFileNameW(OPENFILENAMEW* ofn) { return file_dialog(ofn, false); }
BOOL GetSaveFileNameW(OPENFILENAMEW* ofn) { return file_dialog(ofn, true); }

// ---------------------------------------------------------------- helpers
std::string ft_path(const wchar_t* path) { return utf8(path); }

bool ft_run_command(const char* cmd, bool wait, std::string& output)
{
	output.clear();
	if (!cmd || !*cmd) return false;
	const gchar* argv[] = {"/bin/sh", "-c", cmd, nullptr};
	GError* e = nullptr;
	if (!wait) {
		bool ok = g_spawn_async(nullptr, (gchar**)argv, nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, nullptr, &e);
		if (e) g_error_free(e);
		return ok;
	}
	gchar* out = nullptr;
	gchar* err = nullptr;
	bool ok = g_spawn_sync(nullptr, (gchar**)argv, nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, &out, &err, nullptr, &e);
	if (out) output = out;
	if (err) output += err;   // as upstream, which sent stderr to the same pipe
	g_free(out);
	g_free(err);
	if (e) g_error_free(e);
	return ok;
}

bool ft_http_to_file(const wchar_t* server, const wchar_t* request, const wchar_t* path)
{
	std::string req = utf8(request);
	std::string url = "http://" + utf8(server) + (req.empty() || req[0] == '/' ? "" : "/") + req;
	std::string out = utf8(path);
	const gchar* argv[] = {"curl", "-fsSL", "--max-time", "60", "-o", out.c_str(), url.c_str(), nullptr};
	gint status = 1;
	bool ok = g_spawn_sync(nullptr, (gchar**)argv, nullptr, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
	                       nullptr, nullptr, nullptr, nullptr, &status, nullptr);
#if GLIB_CHECK_VERSION(2, 70, 0)
	return ok && g_spawn_check_wait_status(status, nullptr);
#else
	return ok && g_spawn_check_exit_status(status, nullptr);   // the same call before GLib 2.70
#endif
}

bool ft_default_package(std::string& text)
{
	wchar_t home[4096] = {};
	::SendMessage(nppData._nppHandle, NPPM_GETPLUGINHOMEPATH, 4096, (LPARAM)home);
	std::string file = utf8(home) + "/FingerText/Default_Snippet_Package-0.2.0.ftd";
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(file.c_str(), &buf, &len, nullptr)) return false;
	text.assign(buf, len);
	g_free(buf);
	return true;
}
