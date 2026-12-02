// YAML Tools for Notepad++ for Linux: the plugin (menu, results panel, settings).
// Lints YAML with yamllint's default rules, checks Kubernetes manifests (one resource per
// "---" document) including JSON Schema validation with downloaded schemas, fixes base64
// values that are wrapped across lines, and re-indents YAML.
#include <windows.h>
#include <PluginInterface.h>
#include <Notepad_plus_msgs.h>
#include <Docking.h>
#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include "yaml_doc.h"
#include "yaml_lint.h"
#include "k8s.h"
#include "yaml_tidy.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#ifndef YAMLTOOLS_VERSION
#define YAMLTOOLS_VERSION "1.0"
#endif

namespace {

using namespace yt;

NppData g_npp;

enum Cmd {
	CMD_VALIDATE, CMD_LINT, CMD_FIX_BASE64, CMD_REINDENT, CMD_SEP1,
	CMD_RESULTS, CMD_CLEAR_CACHE, CMD_SEP2,
	CMD_SETTINGS, CMD_ABOUT,
	CMD_COUNT
};
FuncItem g_funcs[CMD_COUNT];
ShortcutKey g_keys[CMD_COUNT];

// ---------------------------------------------------------------- settings
struct Settings {
	LintConfig lint;
	bool lintWhenValidating = true;
	K8sOptions k8s;
	std::string k8sVersion = "master";
	bool strict = true, download = true, crdCatalog = true;
	int reindentStep = 2;
} g_set;

SchemaStore g_schemas;

std::string configPath()
{
	wchar_t dir[1024] = {};
	::SendMessage(g_npp._nppHandle, NPPM_GETPLUGINSCONFIGDIR, 1024, reinterpret_cast<LPARAM>(dir));
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(dir), -1, nullptr, nullptr, nullptr);
	std::string d = s && *s ? s : (g_getenv("NPP_HOME") && *g_getenv("NPP_HOME") ? std::string(g_getenv("NPP_HOME")) : std::string(g_get_home_dir()) + "/.notepadpp-linux") + "/plugins/config";
	g_free(s);
	g_mkdir_with_parents(d.c_str(), 0755);
	return d + "/YamlTools.ini";
}

struct BoolOpt { const char* key; bool* v; };
struct IntOpt { const char* key; int* v; };

std::vector<BoolOpt> boolOpts()
{
	LintConfig& l = g_set.lint;
	return { { "lint_when_validating", &g_set.lintWhenValidating }, { "schemas", &g_set.k8s.schemas }, { "strict", &g_set.strict },
		{ "download_schemas", &g_set.download }, { "crd_catalog", &g_set.crdCatalog }, { "check_names", &g_set.k8s.names },
		{ "check_labels", &g_set.k8s.labels }, { "check_base64", &g_set.k8s.base64 }, { "check_duplicates", &g_set.k8s.duplicates },
		{ "anchors", &l.anchors }, { "braces", &l.braces }, { "brackets", &l.brackets }, { "colons", &l.colons }, { "commas", &l.commas },
		{ "hyphens", &l.hyphens }, { "comments", &l.comments }, { "comments_indentation", &l.commentsIndentation },
		{ "document_start", &l.documentStart }, { "empty_lines", &l.emptyLines }, { "indentation", &l.indentation },
		{ "indent_sequences", &l.indentSequences }, { "key_duplicates", &l.keyDuplicates }, { "line_length", &l.lineLength },
		{ "new_line_at_end_of_file", &l.newLineAtEndOfFile }, { "new_lines", &l.newLinesUnix }, { "trailing_spaces", &l.trailingSpaces },
		{ "truthy", &l.truthy } };
}

std::vector<IntOpt> intOpts()
{
	return { { "line_length_max", &g_set.lint.lineLengthMax }, { "empty_lines_max", &g_set.lint.emptyLinesMax },
		{ "indent_spaces", &g_set.lint.indentSpaces }, { "reindent_step", &g_set.reindentStep } };
}

void loadSettings()
{
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, configPath().c_str(), G_KEY_FILE_NONE, nullptr)) {
		for (auto& o : boolOpts()) { GError* e = nullptr; gboolean v = g_key_file_get_boolean(kf, "YamlTools", o.key, &e); if (!e) *o.v = v; else g_error_free(e); }
		for (auto& o : intOpts()) { GError* e = nullptr; int v = g_key_file_get_integer(kf, "YamlTools", o.key, &e); if (!e) *o.v = v; else g_error_free(e); }
		gchar* v = g_key_file_get_string(kf, "YamlTools", "kubernetes_version", nullptr);
		if (v) { g_set.k8sVersion = v; g_free(v); }
	}
	g_key_file_free(kf);
}

void saveSettings()
{
	GKeyFile* kf = g_key_file_new();
	for (auto& o : boolOpts()) g_key_file_set_boolean(kf, "YamlTools", o.key, *o.v);
	for (auto& o : intOpts()) g_key_file_set_integer(kf, "YamlTools", o.key, *o.v);
	g_key_file_set_string(kf, "YamlTools", "kubernetes_version", g_set.k8sVersion.c_str());
	g_key_file_save_to_file(kf, configPath().c_str(), nullptr);
	g_key_file_free(kf);
}

void applySchemaSettings()
{
	g_schemas.k8sVersion = g_set.k8sVersion;
	g_schemas.strict = g_set.strict;
	g_schemas.download = g_set.download;
	g_schemas.crdCatalog = g_set.crdCatalog;
}

// ---------------------------------------------------------------- editor
HWND sciHandle()
{
	int which = 0;
	::SendMessage(g_npp._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, reinterpret_cast<LPARAM>(&which));
	return which == 0 ? g_npp._scintillaMainHandle : g_npp._scintillaSecondHandle;
}

LRESULT sci(UINT m, WPARAM w = 0, LPARAM l = 0) { return ::SendMessage(sciHandle(), m, w, l); }

std::string docText()
{
	size_t len = (size_t)sci(SCI_GETLENGTH);
	std::string s(len + 1, '\0');
	sci(SCI_GETTEXT, len + 1, reinterpret_cast<LPARAM>(&s[0]));
	s.resize(len);
	return s;
}

void setDocText(const std::string& t)
{
	// one undo step; keeps the caret's line
	size_t line = (size_t)sci(SCI_LINEFROMPOSITION, sci(SCI_GETCURRENTPOS));
	sci(SCI_BEGINUNDOACTION);
	sci(SCI_SETTARGETRANGE, 0, sci(SCI_GETLENGTH));
	sci(SCI_REPLACETARGET, t.size(), reinterpret_cast<LPARAM>(t.c_str()));
	sci(SCI_ENDUNDOACTION);
	sci(SCI_GOTOPOS, sci(SCI_POSITIONFROMLINE, line));
}

GtkWindow* mainWindow()
{
	GtkWidget* w = static_cast<GtkWidget*>(g_npp._nppHandle);
	if (w && GTK_IS_WIDGET(w)) { GtkWidget* t = gtk_widget_get_toplevel(w); if (GTK_IS_WINDOW(t)) return GTK_WINDOW(t); }
	return nullptr;
}

void message(const std::string& text, GtkMessageType type = GTK_MESSAGE_INFO)
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, type, GTK_BUTTONS_OK, "%s", text.c_str());
	gtk_window_set_title(GTK_WINDOW(d), "YAML Tools");
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

bool askYesNo(const std::string& text)
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_YES_NO, "%s", text.c_str());
	gtk_window_set_title(GTK_WINDOW(d), "YAML Tools");
	bool yes = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_YES;
	gtk_widget_destroy(d);
	return yes;
}

// ---------------------------------------------------------------- results panel
enum { R_DOC, R_LINE, R_COL, R_LEVEL, R_RULE, R_MSG, R_POS, R_COLS };

struct Results {
	GtkWidget* panel = nullptr;
	GtkWidget* title = nullptr;
	GtkListStore* store = nullptr;

	void create()
	{
		panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
		title = gtk_label_new("");
		gtk_label_set_xalign(GTK_LABEL(title), 0);
		gtk_widget_set_margin_start(title, 4);
		gtk_box_pack_start(GTK_BOX(panel), title, FALSE, FALSE, 2);
		store = gtk_list_store_new(R_COLS, G_TYPE_INT, G_TYPE_INT, G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT64);
		GtkWidget* view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
		auto col = [&](const char* name, int c, bool expand) {
			GtkCellRenderer* r = gtk_cell_renderer_text_new();
			GtkTreeViewColumn* tc = gtk_tree_view_column_new_with_attributes(name, r, "text", c, nullptr);
			gtk_tree_view_column_set_resizable(tc, TRUE);
			gtk_tree_view_column_set_expand(tc, expand);
			gtk_tree_view_column_set_sort_column_id(tc, c);
			gtk_tree_view_append_column(GTK_TREE_VIEW(view), tc);
		};
		col("Doc", R_DOC, false);
		col("Line", R_LINE, false);
		col("Col", R_COL, false);
		col("Level", R_LEVEL, false);
		col("Rule", R_RULE, false);
		col("Message", R_MSG, true);
		g_signal_connect(view, "row-activated", G_CALLBACK(+[](GtkTreeView* v, GtkTreePath* p, GtkTreeViewColumn*, gpointer) {
			GtkTreeModel* m = gtk_tree_view_get_model(v);
			GtkTreeIter it;
			if (!gtk_tree_model_get_iter(m, &it, p)) return;
			gint64 pos = 0;
			gtk_tree_model_get(m, &it, R_POS, &pos, -1);
			sci(SCI_GOTOPOS, (WPARAM)pos);
			sci(SCI_SCROLLCARET);
			gtk_widget_grab_focus(static_cast<GtkWidget*>(sciHandle()));
		}), nullptr);
		GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
		gtk_container_add(GTK_CONTAINER(sw), view);
		gtk_box_pack_start(GTK_BOX(panel), sw, TRUE, TRUE, 0);
		gtk_widget_show_all(panel);
		auto check = +[](GtkWidget*, gpointer on) {
			::SendMessage(g_npp._nppHandle, NPPM_SETMENUITEMCHECK, g_funcs[CMD_RESULTS]._cmdID, GPOINTER_TO_INT(on));
		};
		g_signal_connect(panel, "show", G_CALLBACK(check), GINT_TO_POINTER(1));
		g_signal_connect(panel, "hide", G_CALLBACK(check), GINT_TO_POINTER(0));
		g_object_ref_sink(panel);
		tTbData data {};
		data.hClient = panel;
		data.uMask = DWS_DF_CONT_BOTTOM;
		data.pszModuleName = L"YamlTools.so";
		data.pszName = L"YAML Tools";
		data.dlgID = CMD_RESULTS;
		::SendMessage(g_npp._nppHandle, NPPM_DMMREGASDCKDLG, 0, reinterpret_cast<LPARAM>(&data));
	}

	void show(const std::vector<Problem>& ps, const std::string& heading)
	{
		if (!panel) create();
		gtk_list_store_clear(store);
		for (auto& p : ps) {
			GtkTreeIter it;
			gtk_list_store_append(store, &it);
			gtk_list_store_set(store, &it, R_DOC, p.doc, R_LINE, p.line, R_COL, p.col, R_LEVEL, p.level.c_str(), R_RULE, p.rule.c_str(),
				R_MSG, p.message.c_str(), R_POS, (gint64)p.pos, -1);
		}
		gtk_label_set_text(GTK_LABEL(title), heading.c_str());
		::SendMessage(g_npp._nppHandle, NPPM_DMMSHOW, 0, reinterpret_cast<LPARAM>(panel));
	}
} g_results;

std::string summary(const std::vector<Problem>& ps, size_t docs)
{
	int e = 0, w = 0, i = 0;
	for (auto& p : ps) (p.level == "error" ? e : p.level == "warning" ? w : i)++;
	std::string s = std::to_string(e) + (e == 1 ? " error, " : " errors, ") + std::to_string(w) + (w == 1 ? " warning" : " warnings");
	if (i) s += ", " + std::to_string(i) + " notes";
	return s + " in " + std::to_string(docs) + (docs == 1 ? " document" : " documents");
}

// ---------------------------------------------------------------- commands
void runChecks(bool kubernetes)
{
	std::string text = docText();
	if (text.find_first_not_of(" \t\r\n") == std::string::npos) { message("The document is empty."); return; }
	GdkWindow* gw = mainWindow() ? gtk_widget_get_window(GTK_WIDGET(mainWindow())) : nullptr;
	GdkCursor* busy = gw ? gdk_cursor_new_from_name(gdk_window_get_display(gw), "wait") : nullptr;
	if (gw && busy) { gdk_window_set_cursor(gw, busy); while (gtk_events_pending()) gtk_main_iteration(); }
	YamlStream ys = loadYaml(text);
	std::vector<Problem> ps;
	if (!kubernetes || g_set.lintWhenValidating) ps = lintYaml(text, g_set.lint, ys);
	else if (ys.syntaxError) ps.push_back(ys.error);
	std::vector<Fix> fixes;
	if (kubernetes) {
		applySchemaSettings();
		std::vector<Problem> k = checkKubernetes(text, ys, g_set.k8s, &g_schemas, &fixes);
		ps.insert(ps.end(), k.begin(), k.end());
		std::stable_sort(ps.begin(), ps.end(), [](const Problem& a, const Problem& b) { return a.line != b.line ? a.line < b.line : a.col < b.col; });
	}
	if (gw) gdk_window_set_cursor(gw, nullptr);
	if (busy) g_object_unref(busy);
	std::string heading = std::string(kubernetes ? "Kubernetes validation: " : "YAML lint: ") + summary(ps, ys.docs.size());
	if (ys.syntaxError) heading += " (stopped at a syntax error on line " + std::to_string(ys.error.line) + ")";
	g_results.show(ps, heading);
	if (!fixes.empty() &&
	    askYesNo(std::to_string(fixes.size()) + (fixes.size() == 1 ? " base64 value is" : " base64 values are") +
	             " wrapped across lines. Kubernetes needs base64 data on one line.\n\nJoin them now? (Undo restores them.)")) {
		setDocText(applyFixes(text, fixes));
		runChecks(kubernetes);
		return;
	}
	if (ps.empty()) message(std::string("No problems found") + " in " + std::to_string(ys.docs.size()) + (ys.docs.size() == 1 ? " document." : " documents."));
}

void cmdValidate() { runChecks(true); }
void cmdLint() { runChecks(false); }

void cmdFixBase64()
{
	std::string text = docText();
	YamlStream ys = loadYaml(text);
	K8sOptions o;
	o.schemas = false;
	std::vector<Fix> fixes;
	checkKubernetes(text, ys, o, nullptr, &fixes);
	if (fixes.empty()) {
		message(ys.syntaxError ? "The YAML has a syntax error on line " + std::to_string(ys.error.line) + "; fix that first."
		                       : "No wrapped base64 values were found (Secret data, ConfigMap binaryData, caBundle, kubeconfig *-data).");
		return;
	}
	setDocText(applyFixes(text, fixes));
	message("Joined " + std::to_string(fixes.size()) + (fixes.size() == 1 ? " base64 value" : " base64 values") + " onto one line.");
}

void cmdReindent()
{
	TidyOptions o;
	o.indent_step = std::max(1, g_set.reindentStep);
	std::string text = docText();
	std::string out = yaml_tidy(text, o);
	if (out != text) setDocText(out);
}

void cmdResults()
{
	if (!g_results.panel) g_results.show({}, "No checks have been run yet.");
	else if (gtk_widget_get_visible(g_results.panel)) ::SendMessage(g_npp._nppHandle, NPPM_DMMHIDE, 0, reinterpret_cast<LPARAM>(g_results.panel));
	else ::SendMessage(g_npp._nppHandle, NPPM_DMMSHOW, 0, reinterpret_cast<LPARAM>(g_results.panel));
}

void cmdClearCache()
{
	g_schemas.clearCache();
	message("The downloaded Kubernetes schemas were removed; they are downloaded again when needed.");
}

// ---------------------------------------------------------------- settings dialog
void cmdSettings()
{
	GtkWidget* d = gtk_dialog_new_with_buttons("YAML Tools Settings", mainWindow(), GTK_DIALOG_MODAL,
		"_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, nullptr);
	gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
	GtkWidget* nb = gtk_notebook_new();
	gtk_container_set_border_width(GTK_CONTAINER(nb), 8);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), nb, TRUE, TRUE, 0);
	auto page = [&](const char* name) {
		GtkWidget* g = gtk_grid_new();
		gtk_grid_set_row_spacing(GTK_GRID(g), 4);
		gtk_grid_set_column_spacing(GTK_GRID(g), 12);
		gtk_container_set_border_width(GTK_CONTAINER(g), 10);
		gtk_notebook_append_page(GTK_NOTEBOOK(nb), g, gtk_label_new(name));
		return g;
	};
	struct CheckW { GtkWidget* w; bool* v; };
	struct SpinW { GtkWidget* w; int* v; };
	std::vector<CheckW> checks;
	std::vector<SpinW> spins;
	auto check = [&](GtkWidget* g, int& row, const char* label, bool* v, const char* tip = nullptr) {
		GtkWidget* c = gtk_check_button_new_with_label(label);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), *v);
		if (tip) gtk_widget_set_tooltip_text(c, tip);
		gtk_grid_attach(GTK_GRID(g), c, 0, row++, 2, 1);
		checks.push_back({ c, v });
	};
	auto spin = [&](GtkWidget* g, int& row, const char* label, int* v, int lo, int hi, const char* tip = nullptr) {
		GtkWidget* l = gtk_label_new(label);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 1);
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), *v);
		if (tip) { gtk_widget_set_tooltip_text(l, tip); gtk_widget_set_tooltip_text(s, tip); }
		gtk_grid_attach(GTK_GRID(g), l, 0, row, 1, 1);
		gtk_grid_attach(GTK_GRID(g), s, 1, row++, 1, 1);
		spins.push_back({ s, v });
	};

	GtkWidget* k = page("Kubernetes");
	int r = 0;
	GtkWidget* vl = gtk_label_new("Kubernetes version of the schemas");
	gtk_label_set_xalign(GTK_LABEL(vl), 0);
	GtkWidget* ver = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(ver), g_set.k8sVersion.c_str());
	gtk_widget_set_tooltip_text(ver, "\"master\" (the latest), or a release such as v1.31.0");
	gtk_grid_attach(GTK_GRID(k), vl, 0, r, 1, 1);
	gtk_grid_attach(GTK_GRID(k), ver, 1, r++, 1, 1);
	check(k, r, "Validate against the Kubernetes schemas", &g_set.k8s.schemas);
	check(k, r, "Strict schemas (unknown fields are errors)", &g_set.strict);
	check(k, r, "Download schemas when needed (with curl)", &g_set.download,
		"From github.com/yannh/kubernetes-json-schema and github.com/datreeio/CRDs-catalog, cached in ~/.notepadpp-linux/cache/yaml-tools");
	check(k, r, "Look up custom resources in the CRDs catalog", &g_set.crdCatalog);
	check(k, r, "Check names (RFC 1123)", &g_set.k8s.names);
	check(k, r, "Check labels, selectors and annotations", &g_set.k8s.labels);
	check(k, r, "Check base64 fields (Secret data, caBundle...)", &g_set.k8s.base64);
	check(k, r, "Report duplicate resources", &g_set.k8s.duplicates);
	check(k, r, "Lint the YAML too when validating", &g_set.lintWhenValidating);

	GtkWidget* l = page("Lint rules");
	r = 0;
	LintConfig& c = g_set.lint;
	check(l, r, "line-length", &c.lineLength);
	spin(l, r, "    maximum line length", &c.lineLengthMax, 20, 1000);
	check(l, r, "document-start (a \"---\" at the start)", &c.documentStart);
	check(l, r, "indentation", &c.indentation);
	spin(l, r, "    spaces (0 = whatever the file uses)", &c.indentSpaces, 0, 16);
	check(l, r, "    indent sequences under their key", &c.indentSequences);
	check(l, r, "truthy (yes/no/on/off are booleans)", &c.truthy);
	check(l, r, "comments / comments-indentation", &c.comments);
	check(l, r, "empty-lines", &c.emptyLines);
	spin(l, r, "    maximum consecutive blank lines", &c.emptyLinesMax, 0, 100);
	check(l, r, "trailing-spaces", &c.trailingSpaces);
	check(l, r, "key-duplicates", &c.keyDuplicates);
	check(l, r, "new-line-at-end-of-file / new-lines", &c.newLineAtEndOfFile);
	check(l, r, "spacing: braces, brackets, colons, commas, hyphens", &c.colons);
	check(l, r, "anchors", &c.anchors);

	GtkWidget* f = page("Re-indent");
	r = 0;
	spin(f, r, "Indent step (spaces)", &g_set.reindentStep, 1, 8);

	gtk_widget_show_all(d);
	gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(d), GTK_RESPONSE_OK));
	if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
		for (auto& ch : checks) *ch.v = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ch.w));
		for (auto& s : spins) *s.v = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(s.w));
		// grouped options
		c.commentsIndentation = c.comments;
		c.newLinesUnix = c.newLineAtEndOfFile;
		c.braces = c.brackets = c.commas = c.hyphens = c.colons;
		std::string v = gtk_entry_get_text(GTK_ENTRY(ver));
		g_set.k8sVersion = v.empty() ? "master" : v;
		saveSettings();
	}
	gtk_widget_destroy(d);
}

void cmdAbout()
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK, "YAML Tools " YAMLTOOLS_VERSION);
	gtk_window_set_title(GTK_WINDOW(d), "About YAML Tools");
	gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d),
		"YAML linting with yamllint's default rules, Kubernetes manifest checks (each \"---\" document is a "
		"resource) with JSON Schema validation against the Kubernetes schemas (yannh/kubernetes-json-schema) and "
		"the CRDs catalog (datreeio/CRDs-catalog), fixing base64 values wrapped across lines, and re-indenting.\n\n"
		"Written for Notepad++ for Linux. Uses libyaml (MIT) and the JsonTools engine (Apache-2.0).");
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

void setItem(Cmd c, const wchar_t* name, PFUNCPLUGINCMD f, bool ctrl = false, bool alt = false, bool shift = false, unsigned char key = 0)
{
	wcsncpy(g_funcs[c]._itemName, name, sizeof(g_funcs[c]._itemName) / sizeof(wchar_t) - 1);
	g_funcs[c]._pFunc = f;
	if (key) { g_keys[c] = ShortcutKey{ ctrl, alt, shift, key }; g_funcs[c]._pShKey = &g_keys[c]; }
}

}  // namespace

extern "C" __declspec(dllexport) void setInfo(NppData data)
{
	g_npp = data;
	loadSettings();
	setItem(CMD_VALIDATE, L"&Validate Kubernetes YAML", cmdValidate, true, true, true, 'K');
	setItem(CMD_LINT, L"&Lint YAML (yamllint rules)", cmdLint);
	setItem(CMD_FIX_BASE64, L"&Fix wrapped base64 values", cmdFixBase64);
	setItem(CMD_REINDENT, L"&Re-indent YAML (tabs \x2192 spaces)", cmdReindent);
	setItem(CMD_RESULTS, L"Show &results panel", cmdResults);
	setItem(CMD_CLEAR_CACHE, L"&Clear downloaded schemas", cmdClearCache);
	setItem(CMD_SETTINGS, L"&Settings...", cmdSettings);
	setItem(CMD_ABOUT, L"&About", cmdAbout);
}

extern "C" __declspec(dllexport) const wchar_t* getName() { return L"YAML Tools"; }

extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* n) { *n = CMD_COUNT; return g_funcs; }

extern "C" __declspec(dllexport) void beNotified(SCNotification* n)
{
	if (n->nmhdr.code == NPPN_SHUTDOWN) saveSettings();
}

extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) { return TRUE; }

extern "C" __declspec(dllexport) BOOL isUnicode() { return TRUE; }
