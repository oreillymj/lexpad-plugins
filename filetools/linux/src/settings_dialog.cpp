// Datamodder File Tools for Notepad++ for Linux: settings and About dialogs in GTK.
// Same pages, options, profiles and messages as the Win32 settings_dialog.cpp of
// https://github.com/dm-utils/filetools (MIT licence); the profile JSON helpers are unchanged.
#include <windows.h>
#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>
#include "settings.h"
#include "settings_io.h"
#include "resource.h"   // FILETOOLS_VERSION

YamlSettings g_settings;

// ─── INI persistence (read/write lives in settings_io.cpp, shared with the CLI) ──
static std::string ini_dir()
{
	std::string p = settings_narrow(default_ini_path().c_str());
	return p.substr(0, p.find_last_of('/'));
}

static std::wstring get_ini_path()
{
	g_mkdir_with_parents(ini_dir().c_str(), 0700);
	return default_ini_path();
}

void save_settings() { write_settings_ini(get_ini_path(), g_settings); }
void load_settings() { g_settings = read_settings_ini(get_ini_path()); }

bool confirm_format_on_save(HWND owner)
{
	return MessageBoxW(owner,
	           L"Format on Save reindents a file every time you save it.\n\n"
	           L"Only files with the extension .yaml or .yml are reindented. "
	           L"All other files are left untouched.\n\n"
	           L"This option switches itself off again when Notepad++ restarts.\n\n"
	           L"Turn Format on Save on?",
	           L"Datamodder File Tools - Format on Save",
	           MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) == IDOK;
}

// ─── JSON serialization (unchanged from the Windows version) ──────────────────
static std::string jstr(const char* key, const char* val) { return std::string("  \"") + key + "\": \"" + val + "\""; }
static std::string jbool(const char* key, bool val) { return std::string("  \"") + key + "\": " + (val ? "true" : "false"); }
static std::string jint(const char* key, int val)
{
	char buf[24] = {};
	snprintf(buf, sizeof buf, "%d", val);
	return std::string("  \"") + key + "\": " + buf;
}
static std::string json_get_str(const std::string& j, const char* key)
{
	std::string pat = std::string("\"") + key + "\": \"";
	auto p = j.find(pat);
	if (p == std::string::npos) return "";
	p += pat.size();
	auto e = j.find('"', p);
	return e == std::string::npos ? "" : j.substr(p, e - p);
}
static bool json_get_bool(const std::string& j, const char* key, bool def)
{
	std::string pat = std::string("\"") + key + "\": ";
	auto p = j.find(pat);
	if (p == std::string::npos) return def;
	p += pat.size();
	if (p + 4 <= j.size() && j.compare(p, 4, "true") == 0) return true;
	if (p + 5 <= j.size() && j.compare(p, 5, "false") == 0) return false;
	return def;
}
static int json_get_int(const std::string& j, const char* key, int def)
{
	std::string pat = std::string("\"") + key + "\": ";
	auto p = j.find(pat);
	if (p == std::string::npos) return def;
	p += pat.size();
	if (p < j.size() && (std::isdigit((unsigned char)j[p]) || j[p] == '-')) return std::atoi(j.c_str() + p);
	return def;
}
static std::string settings_to_json(const YamlSettings& s)
{
	std::string j = "{\n";
	std::vector<std::string> lines;
	lines.push_back(jint("indent_step", s.tidy.indent_step));
	lines.push_back(jint("tab_width", s.tidy.tab_width));
	lines.push_back(jint("max_blank", s.tidy.max_blank));
	lines.push_back(jbool("strip_trailing_ws", s.tidy.strip_trailing_ws));
	lines.push_back(jbool("final_newline", s.tidy.final_newline));
	lines.push_back(jstr("json_indent", s.json_indent == JsonIndent::Four ? "4" : "2"));
	lines.push_back(jbool("json_sort_keys", s.json_sort_keys));
	lines.push_back(jstr("csv_quote_mode", s.csv_quote_mode == CsvQuoteMode::Always ? "always" : "ifneeded"));
	lines.push_back(jstr("duckdb_path", s.duckdb_path.c_str()));
	for (size_t i = 0; i < lines.size(); ++i) j += lines[i] + (i + 1 < lines.size() ? ",\n" : "\n");
	j += "}\n";
	return j;
}
static YamlSettings settings_from_json(const std::string& j)
{
	YamlSettings s;
	auto gs = [&](const char* k) { return json_get_str(j, k); };
	auto gb = [&](const char* k, bool d) { return json_get_bool(j, k, d); };
	auto gi = [&](const char* k, int d) { return json_get_int(j, k, d); };
	s.tidy.indent_step = gi("indent_step", 2);
	s.tidy.tab_width = gi("tab_width", 2);
	s.tidy.max_blank = gi("max_blank", 1);
	s.tidy.strip_trailing_ws = gb("strip_trailing_ws", true);
	s.tidy.final_newline = gb("final_newline", true);
	s.json_indent = gs("json_indent") == "4" ? JsonIndent::Four : JsonIndent::Two;
	s.json_sort_keys = gb("json_sort_keys", false);
	s.csv_quote_mode = gs("csv_quote_mode") == "always" ? CsvQuoteMode::Always : CsvQuoteMode::OnlyIfNeeded;
	s.duckdb_path = gs("duckdb_path");
	// Not part of a profile: loading one keeps the current session's choice.
	s.format_on_save = g_settings.format_on_save;
	return s;
}

// ─── profile files ─────────────────────────────────────────────────────────────
static std::string profiles_dir()
{
	std::string d = ini_dir() + "/FileTools_profiles";
	g_mkdir_with_parents(d.c_str(), 0700);
	return d;
}
static bool write_text_file(const std::string& path, const std::string& content)
{
	return g_file_set_contents(path.c_str(), content.data(), (gssize)content.size(), nullptr);
}
static std::string read_text_file(const std::string& path)
{
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(path.c_str(), &buf, &len, nullptr)) return "";
	std::string r = (len > 0 && len <= 512 * 1024) ? std::string(buf, len) : "";
	g_free(buf);
	return r;
}
static std::vector<std::string> list_profiles()
{
	std::vector<std::string> names;
	GDir* d = g_dir_open(profiles_dir().c_str(), 0, nullptr);
	if (!d) return names;
	while (const char* n = g_dir_read_name(d)) {
		std::string s = n;
		if (s.size() > 5 && s.compare(s.size() - 5, 5, ".json") == 0) names.push_back(s.substr(0, s.size() - 5));
	}
	g_dir_close(d);
	std::sort(names.begin(), names.end());
	return names;
}

// ─── dialog ────────────────────────────────────────────────────────────────────
namespace {
struct Ui {
	GtkWidget* dlg;
	GtkWidget *yIndent, *yTab, *yBlank, *yStrip, *yFinal;
	GtkWidget *j2, *j4, *jSort;
	GtkWidget *cIfNeeded, *cAlways;
	GtkWidget* duck;
	GtkWidget* fos;
	GtkWidget* list;
	GtkWidget* profName;
};

std::wstring wide(const std::string& s) { return settings_widen(s); }

GtkWidget* spin(int lo, int hi) { return gtk_spin_button_new_with_range(lo, hi, 1); }

GtkWidget* frame(GtkWidget* box, const char* title)
{
	GtkWidget* f = gtk_frame_new(title);
	GtkWidget* inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
	gtk_container_add(GTK_CONTAINER(f), inner);
	gtk_box_pack_start(GTK_BOX(box), f, FALSE, FALSE, 0);
	return inner;
}

GtkWidget* labeled(GtkWidget* box, const char* text, GtkWidget* w)
{
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	GtkWidget* l = gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	gtk_box_pack_start(GTK_BOX(row), l, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(row), w, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
	return w;
}

bool on(GtkWidget* w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)); }
void set(GtkWidget* w, bool v) { gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), v); }

void settings_to_ui(Ui& u)
{
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(u.yIndent), g_settings.tidy.indent_step);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(u.yTab), g_settings.tidy.tab_width);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(u.yBlank), g_settings.tidy.max_blank);
	set(u.yStrip, g_settings.tidy.strip_trailing_ws);
	set(u.yFinal, g_settings.tidy.final_newline);
	set(g_settings.json_indent == JsonIndent::Four ? u.j4 : u.j2, true);
	set(u.jSort, g_settings.json_sort_keys);
	set(g_settings.csv_quote_mode == CsvQuoteMode::Always ? u.cAlways : u.cIfNeeded, true);
	gtk_entry_set_text(GTK_ENTRY(u.duck), g_settings.duckdb_path.c_str());
	set(u.fos, g_settings.format_on_save);
}

void ui_to_settings(Ui& u)
{
	g_settings.tidy.indent_step = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(u.yIndent));
	g_settings.tidy.tab_width = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(u.yTab));
	g_settings.tidy.max_blank = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(u.yBlank));
	g_settings.tidy.strip_trailing_ws = on(u.yStrip);
	g_settings.tidy.final_newline = on(u.yFinal);
	g_settings.json_indent = on(u.j4) ? JsonIndent::Four : JsonIndent::Two;
	g_settings.json_sort_keys = on(u.jSort);
	g_settings.csv_quote_mode = on(u.cAlways) ? CsvQuoteMode::Always : CsvQuoteMode::OnlyIfNeeded;
	g_settings.duckdb_path = gtk_entry_get_text(GTK_ENTRY(u.duck));
	bool fos = on(u.fos);
	if (fos && !g_settings.format_on_save && !confirm_format_on_save(u.dlg)) {
		fos = false;
		set(u.fos, false);
	}
	g_settings.format_on_save = fos;
}

void refresh_profile_list(Ui& u)
{
	GList* kids = gtk_container_get_children(GTK_CONTAINER(u.list));
	for (GList* k = kids; k; k = k->next) gtk_widget_destroy(GTK_WIDGET(k->data));
	g_list_free(kids);
	for (const auto& n : list_profiles()) {
		GtkWidget* l = gtk_label_new(n.c_str());
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_widget_set_margin_start(l, 4);
		gtk_list_box_insert(GTK_LIST_BOX(u.list), l, -1);
	}
	gtk_widget_show_all(u.list);
}

std::string selected_profile(Ui& u)
{
	GtkListBoxRow* r = gtk_list_box_get_selected_row(GTK_LIST_BOX(u.list));
	if (!r) return "";
	return gtk_label_get_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(r))));
}

void load_profile(Ui& u)
{
	std::string name = selected_profile(u);
	if (name.empty()) return;
	std::string json = read_text_file(profiles_dir() + "/" + name + ".json");
	if (json.empty()) return;
	g_settings = settings_from_json(json);
	settings_to_ui(u);
	std::wstring m = L"Profile '" + wide(name) + L"' loaded.";
	MessageBoxW(u.dlg, m.c_str(), L"Datamodder File Tools", MB_OK | MB_ICONINFORMATION);
}

std::string choose_file(Ui& u, bool save)
{
	GtkWidget* fc = gtk_file_chooser_dialog_new(save ? "Export settings to JSON" : "Import settings from JSON", GTK_WINDOW(u.dlg),
	                                            save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN,
	                                            "_Cancel", GTK_RESPONSE_CANCEL, save ? "_Save" : "_Open", GTK_RESPONSE_ACCEPT, NULL);
	GtkFileFilter* f = gtk_file_filter_new();
	gtk_file_filter_set_name(f, "JSON files");
	gtk_file_filter_add_pattern(f, "*.json");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(fc), f);
	GtkFileFilter* all = gtk_file_filter_new();
	gtk_file_filter_set_name(all, "All files");
	gtk_file_filter_add_pattern(all, "*");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(fc), all);
	if (save) {
		gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(fc), TRUE);
		gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(fc), "settings.json");
	}
	std::string r;
	if (gtk_dialog_run(GTK_DIALOG(fc)) == GTK_RESPONSE_ACCEPT) {
		gchar* fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(fc));
		if (fn) r = fn;
		g_free(fn);
	}
	gtk_widget_destroy(fc);
	if (save && !r.empty() && r.find('.', r.find_last_of('/') + 1) == std::string::npos) r += ".json";
	return r;
}

GtkWidget* button(GtkWidget* box, const char* label, void (*cb)(Ui&), Ui* u)
{
	GtkWidget* b = gtk_button_new_with_mnemonic(label);
	g_object_set_data(G_OBJECT(b), "cb", reinterpret_cast<gpointer>(cb));
	g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkButton* btn, gpointer p) {
		reinterpret_cast<void (*)(Ui&)>(g_object_get_data(G_OBJECT(btn), "cb"))(*static_cast<Ui*>(p));
	}), u);
	gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
	return b;
}
}

void show_settings_dialog(HWND parent)
{
	Ui u {};
	u.dlg = gtk_dialog_new_with_buttons("Datamodder File Tools - Settings", GTK_WINDOW(parent), GTK_DIALOG_MODAL,
	                                    "_Cancel", GTK_RESPONSE_CANCEL, "_Save", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(u.dlg), GTK_RESPONSE_OK);
	gtk_window_set_default_size(GTK_WINDOW(u.dlg), 640, 470);
	GtkWidget* content = gtk_dialog_get_content_area(GTK_DIALOG(u.dlg));
	GtkWidget* hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	gtk_box_pack_start(GTK_BOX(content), hbox, TRUE, TRUE, 0);
	GtkWidget* stack = gtk_stack_new();
	GtkWidget* side = gtk_stack_sidebar_new();
	gtk_stack_sidebar_set_stack(GTK_STACK_SIDEBAR(side), GTK_STACK(stack));
	gtk_widget_set_size_request(side, 130, -1);
	gtk_box_pack_start(GTK_BOX(hbox), side, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(hbox), stack, TRUE, TRUE, 0);
	auto page = [&](const char* name) {
		GtkWidget* b = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
		gtk_container_set_border_width(GTK_CONTAINER(b), 10);
		gtk_stack_add_titled(GTK_STACK(stack), b, name, name);
		return b;
	};

	// YAML
	GtkWidget* p = page("YAML");
	GtkWidget* f = frame(p, "Indentation");
	u.yIndent = labeled(f, "Indent step (spaces per level):", spin(1, 16));
	u.yTab = labeled(f, "Tab width (spaces per tab):", spin(1, 16));
	u.yBlank = labeled(f, "Max. consecutive blank lines:", spin(0, 99));
	f = frame(p, "Cleanup");
	u.yStrip = gtk_check_button_new_with_label("Strip trailing whitespace");
	u.yFinal = gtk_check_button_new_with_label("Ensure a final newline");
	gtk_box_pack_start(GTK_BOX(f), u.yStrip, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(f), u.yFinal, FALSE, FALSE, 0);

	// JSON
	p = page("JSON");
	f = frame(p, "Pretty-print indent");
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
	u.j2 = gtk_radio_button_new_with_label(nullptr, "2 spaces");
	u.j4 = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(u.j2), "4 spaces");
	gtk_box_pack_start(GTK_BOX(row), u.j2, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), u.j4, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(f), row, FALSE, FALSE, 0);
	u.jSort = gtk_check_button_new_with_label("Sort keys by default when pretty-printing");
	gtk_box_pack_start(GTK_BOX(p), u.jSort, FALSE, FALSE, 0);

	// CSV
	p = page("CSV");
	f = frame(p, "Quoting");
	u.cIfNeeded = gtk_radio_button_new_with_label(nullptr, "Only when needed  (value contains the delimiter, a quote or a newline)");
	u.cAlways = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(u.cIfNeeded), "Always");
	gtk_box_pack_start(GTK_BOX(f), u.cIfNeeded, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(f), u.cAlways, FALSE, FALSE, 0);
	GtkWidget* note = gtk_label_new("Applies to Align columns. Use CSV → Add quotes / Remove quotes from the menu for a one-off pass over a file.");
	gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
	gtk_label_set_xalign(GTK_LABEL(note), 0);
	gtk_box_pack_start(GTK_BOX(p), note, FALSE, FALSE, 0);

	// Parquet
	p = page("Parquet");
	f = frame(p, "duckdb location");
	GtkWidget* hint = gtk_label_new("Leave empty to search PATH, then next to the plugin:");
	gtk_label_set_xalign(GTK_LABEL(hint), 0);
	gtk_box_pack_start(GTK_BOX(f), hint, FALSE, FALSE, 0);
	row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	u.duck = gtk_entry_new();
	gtk_box_pack_start(GTK_BOX(row), u.duck, TRUE, TRUE, 0);
	button(row, "_Browse...", [](Ui& ui) {
		GtkWidget* fc = gtk_file_chooser_dialog_new("Locate duckdb", GTK_WINDOW(ui.dlg), GTK_FILE_CHOOSER_ACTION_OPEN,
		                                            "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
		if (gtk_dialog_run(GTK_DIALOG(fc)) == GTK_RESPONSE_ACCEPT) {
			gchar* fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(fc));
			if (fn) gtk_entry_set_text(GTK_ENTRY(ui.duck), fn);
			g_free(fn);
		}
		gtk_widget_destroy(fc);
	}, &u);
	gtk_box_pack_start(GTK_BOX(f), row, FALSE, FALSE, 0);

	// Behavior & profiles
	p = page("Behavior");
	f = frame(p, "Behavior");
	u.fos = gtk_check_button_new_with_label("Format on Save  (reindent .yaml/.yml files on save; off after restart)");
	gtk_box_pack_start(GTK_BOX(f), u.fos, FALSE, FALSE, 0);
	f = frame(p, "Saved profiles");
	row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
	gtk_widget_set_size_request(sw, -1, 120);
	u.list = gtk_list_box_new();
	gtk_container_add(GTK_CONTAINER(sw), u.list);
	gtk_box_pack_start(GTK_BOX(row), sw, TRUE, TRUE, 0);
	GtkWidget* btns = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	button(btns, "_Load", load_profile, &u);
	button(btns, "_Delete", [](Ui& ui) {
		std::string name = selected_profile(ui);
		if (name.empty()) return;
		std::wstring m = L"Delete profile \"" + wide(name) + L"\"?";
		if (MessageBoxW(ui.dlg, m.c_str(), L"Datamodder File Tools", MB_YESNO | MB_ICONQUESTION) == IDYES) {
			g_unlink((profiles_dir() + "/" + name + ".json").c_str());
			refresh_profile_list(ui);
		}
	}, &u);
	gtk_box_pack_start(GTK_BOX(row), btns, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(f), row, TRUE, TRUE, 0);
	g_signal_connect(u.list, "row-activated", G_CALLBACK(+[](GtkListBox*, GtkListBoxRow*, gpointer p) { load_profile(*static_cast<Ui*>(p)); }), &u);
	f = frame(p, "Save current settings as profile");
	row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_box_pack_start(GTK_BOX(row), gtk_label_new("Name:"), FALSE, FALSE, 0);
	u.profName = gtk_entry_new();
	gtk_box_pack_start(GTK_BOX(row), u.profName, TRUE, TRUE, 0);
	button(row, "_Save", [](Ui& ui) {
		std::string name = gtk_entry_get_text(GTK_ENTRY(ui.profName));
		if (name.empty() || name.find('/') != std::string::npos) return;
		ui_to_settings(ui);
		write_text_file(profiles_dir() + "/" + name + ".json", settings_to_json(g_settings));
		refresh_profile_list(ui);
	}, &u);
	gtk_box_pack_start(GTK_BOX(f), row, FALSE, FALSE, 0);
	row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	button(row, "_Export to JSON...", [](Ui& ui) {
		std::string fn = choose_file(ui, true);
		if (fn.empty()) return;
		ui_to_settings(ui);
		write_text_file(fn, settings_to_json(g_settings));
	}, &u);
	button(row, "_Import from JSON...", [](Ui& ui) {
		std::string fn = choose_file(ui, false);
		if (fn.empty()) return;
		std::string json = read_text_file(fn);
		if (!json.empty()) {
			g_settings = settings_from_json(json);
			settings_to_ui(ui);
		}
	}, &u);
	gtk_box_pack_start(GTK_BOX(p), row, FALSE, FALSE, 0);

	settings_to_ui(u);
	refresh_profile_list(u);
	gtk_widget_show_all(u.dlg);
	YamlSettings before = g_settings;
	if (gtk_dialog_run(GTK_DIALOG(u.dlg)) == GTK_RESPONSE_OK) {
		ui_to_settings(u);
		save_settings();
	} else {
		g_settings = before;   // a loaded/imported profile only counts once saved
	}
	gtk_widget_destroy(u.dlg);
}

void show_about_dialog(HWND parent)
{
	const gchar* authors[] = {"Datamodder", nullptr};
	GtkWidget* dlg = gtk_about_dialog_new();
	gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(parent));
	gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
	gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(dlg), "Datamodder File Tools");
	gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(dlg), FILETOOLS_VERSION);
	gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(dlg),
	    "Tidy, validate and convert YAML, JSON and CSV directly in Notepad++.\n\n"
	    "Features:\n"
	    "- Reindent / tidy YAML (Ctrl+Alt+Y)\n"
	    "- JSON: pretty-print, minify, sort keys, escape/unescape\n"
	    "- CSV: align columns, compact, delimiter convert, sort, transpose, add/remove quotes\n"
	    "- Convert between YAML, JSON, CSV and Parquet (via duckdb)\n"
	    "- Format on Save, with a Settings dialog and saved profiles\n\n"
	    "Project repository: https://github.com/dm-utils/filetools");
	gtk_about_dialog_set_website(GTK_ABOUT_DIALOG(dlg), "https://datamodder.com/utils/file-tools");
	gtk_about_dialog_set_website_label(GTK_ABOUT_DIALOG(dlg), "datamodder.com/utils/file-tools");
	gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(dlg), authors);
	gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(dlg), GTK_LICENSE_MIT_X11);
	gtk_about_dialog_set_logo_icon_name(GTK_ABOUT_DIALOG(dlg), "text-x-generic");
	gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);
}
