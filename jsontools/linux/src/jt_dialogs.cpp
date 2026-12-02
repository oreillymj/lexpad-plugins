// JsonTools for Notepad++ for Linux: settings, JSON to CSV and About dialogs.
#include "jt_plugin.h"
#include "tabularizer.h"

#ifndef JSONTOOLS_VERSION
#define JSONTOOLS_VERSION "8.x"
#endif

namespace jtp {

namespace {

GtkWidget* dialog(const char* title)
{
	GtkWidget* d = gtk_dialog_new_with_buttons(title, mainWindow(), GTK_DIALOG_MODAL,
		"_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, nullptr);
	gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
	gtk_window_set_resizable(GTK_WINDOW(d), FALSE);
	return d;
}

GtkWidget* grid(GtkWidget* d)
{
	GtkWidget* g = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(g), 6);
	gtk_grid_set_column_spacing(GTK_GRID(g), 12);
	gtk_container_set_border_width(GTK_CONTAINER(g), 12);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), g, TRUE, TRUE, 0);
	return g;
}

void label(GtkWidget* g, int row, const char* text, const char* tip = nullptr)
{
	GtkWidget* l = gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	if (tip) gtk_widget_set_tooltip_text(l, tip);
	gtk_grid_attach(GTK_GRID(g), l, 0, row, 1, 1);
}

GtkWidget* spin(GtkWidget* g, int row, const char* text, int value, int lo, int hi, const char* tip = nullptr)
{
	label(g, row, text, tip);
	GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), value);
	gtk_grid_attach(GTK_GRID(g), s, 1, row, 1, 1);
	return s;
}

GtkWidget* check(GtkWidget* g, int row, const char* text, bool value, const char* tip = nullptr)
{
	GtkWidget* c = gtk_check_button_new_with_label(text);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), value);
	if (tip) gtk_widget_set_tooltip_text(c, tip);
	gtk_grid_attach(GTK_GRID(g), c, 0, row, 2, 1);
	return c;
}

GtkWidget* combo(GtkWidget* g, int row, const char* text, std::initializer_list<const char*> items, int active, const char* tip = nullptr)
{
	label(g, row, text, tip);
	GtkWidget* c = gtk_combo_box_text_new();
	for (const char* i : items) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c), i);
	gtk_combo_box_set_active(GTK_COMBO_BOX(c), active);
	gtk_grid_attach(GTK_GRID(g), c, 1, row, 1, 1);
	return c;
}

GtkWidget* entry(GtkWidget* g, int row, const char* text, const std::string& value, const char* tip = nullptr)
{
	label(g, row, text, tip);
	GtkWidget* e = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(e), value.c_str());
	gtk_entry_set_width_chars(GTK_ENTRY(e), 6);
	gtk_grid_attach(GTK_GRID(g), e, 1, row, 1, 1);
	return e;
}

bool on(GtkWidget* c) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(c)); }
int num(GtkWidget* s) { return gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(s)); }
int idx(GtkWidget* c) { return gtk_combo_box_get_active(GTK_COMBO_BOX(c)); }

std::string unescape(const std::string& s)
{
	// lets the user type \t for a tab
	if (s == "\\t") return "\t";
	return s;
}

}  // namespace

void settingsDialog()
{
	Settings& s = g_settings;
	GtkWidget* d = dialog("JsonTools Settings");
	GtkWidget* g = grid(d);
	int r = 0;
	GtkWidget* style = combo(g, r++, "Pretty-print style", { "Google", "Whitesmith", "PPrint" }, (int)s.prettyPrintStyle - (int)PrintStyle::Google,
		"Google: each element on its own line, brackets like K&R C.\nWhitesmith: brackets on their own lines, indented.\nPPrint: short arrays and objects on one line (like Python's pprint).");
	GtkWidget* ind = spin(g, r++, "Indent (spaces)", s.indent, 0, 16, "indent_pretty_print");
	GtkWidget* tabs = check(g, r++, "Indent with tabs", s.tabIndent, "tab_indent_pretty_print");
	GtkWidget* sortKeys = check(g, r++, "Sort keys when formatting", s.sortKeys, "sort_keys");
	GtkWidget* minimal = check(g, r++, "Compress with minimal whitespace", s.minimalWhitespaceCompression,
		"minimal_whitespace_compression: {\"a\":1,\"b\":[2]} instead of {\"a\": 1, \"b\": [2]}");
	GtkWidget* comments = check(g, r++, "Remember comments when formatting", s.rememberComments,
		"remember_comments: keep // and /* */ comments when pretty-printing or compressing");
	GtkWidget* logger = combo(g, r++, "Syntax problems to report", { "Anything not strict JSON", "Allow control characters", "Allow NaN and Infinity",
		  "Allow comments (JSONC)", "Allow JSON5", "Only fatal errors" }, (int)s.loggerLevel,
		"logger_level: STRICT reports everything that isn't strict JSON; JSON5 only reports what isn't valid JSON5; BAD only fatal errors");
	GtkWidget* offer = check(g, r++, "Offer to show syntax errors after parsing", s.offerToShowLint, "offer_to_show_lint");
	GtkWidget* keyStyle = combo(g, r++, "Path style", { "RemesPath ( .a[0] )", "Python ( ['a'][0] )", "JavaScript ( .a[0] )" }, s.keyStyle,
		"key_style: the format of Path to current position");
	GtkWidget* maxProblems = spin(g, r++, "Maximum schema validation problems", s.maxSchemaValidationProblems, 1, 100000, "max_schema_validation_problems");
	GtkWidget* yamlInd = spin(g, r++, "YAML indent", s.yamlIndent, 1, 16, "Indent of JSON to YAML output");
	gtk_widget_show_all(d);
	gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(d), GTK_RESPONSE_OK));
	if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
		s.prettyPrintStyle = (PrintStyle)((int)PrintStyle::Google + std::max(0, idx(style)));
		s.indent = num(ind);
		s.tabIndent = on(tabs);
		s.sortKeys = on(sortKeys);
		s.minimalWhitespaceCompression = on(minimal);
		s.rememberComments = on(comments);
		s.loggerLevel = (Severity)std::max(0, idx(logger));
		s.offerToShowLint = on(offer);
		s.keyStyle = std::max(0, idx(keyStyle));
		s.maxSchemaValidationProblems = num(maxProblems);
		s.yamlIndent = num(yamlInd);
		s.save();
	}
	gtk_widget_destroy(d);
}

void jsonToCsvDialog(const JP& json)
{
	Settings& s = g_settings;
	GtkWidget* d = dialog("JSON to CSV");
	GtkWidget* g = grid(d);
	int r = 0;
	GtkWidget* strat = combo(g, r++, "Strategy", { "Default", "Full recursive", "No recursion", "Stringify iterables" }, s.csvStrategy,
		"Default: find the one table in the JSON and include the values along the path to it.\n"
		"Full recursive: one row per element of an array, nested values become columns (a.b, a.col1...).\n"
		"No recursion: the JSON must already be a table.\n"
		"Stringify iterables: nested arrays and objects are written as JSON strings.");
	GtkWidget* keySep = entry(g, r++, "Key separator", s.csvKeySep, "Joins nested keys into column names");
	GtkWidget* delim = entry(g, r++, "Delimiter", s.csvDelim == "\t" ? "\\t" : s.csvDelim, "One character; \\t for a tab");
	GtkWidget* quote = entry(g, r++, "Quote character", s.csvQuote);
	GtkWidget* eol = combo(g, r++, "Line end", { "LF (\\n)", "CRLF (\\r\\n)", "CR (\\r)" }, s.csvEol);
	GtkWidget* bools = check(g, r++, "Write booleans as 1 and 0", s.csvBoolsAsInts);
	gtk_widget_show_all(d);
	gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(d), GTK_RESPONSE_OK));
	bool ok = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK;
	if (ok) {
		s.csvStrategy = std::max(0, idx(strat));
		s.csvKeySep = gtk_entry_get_text(GTK_ENTRY(keySep));
		s.csvDelim = unescape(gtk_entry_get_text(GTK_ENTRY(delim)));
		s.csvQuote = gtk_entry_get_text(GTK_ENTRY(quote));
		s.csvEol = std::max(0, idx(eol));
		s.csvBoolsAsInts = on(bools);
		s.save();
	}
	gtk_widget_destroy(d);
	if (!ok) return;
	if (s.csvDelim.size() != 1 || s.csvQuote.size() != 1) {
		message("The delimiter and the quote character must each be one character.", "JSON to CSV", GTK_MESSAGE_WARNING);
		return;
	}
	static const TabStrategy strategies[] = { TabStrategy::Default, TabStrategy::FullRecursive, TabStrategy::NoRecursion, TabStrategy::StringifyIterables };
	static const char* eols[] = { "\n", "\r\n", "\r" };
	try {
		JP table = buildTable(json, strategies[s.csvStrategy], s.csvKeySep);
		if (table->arr.empty()) { message("No table was found in the JSON.", "JSON to CSV", GTK_MESSAGE_WARNING); return; }
		std::string csv = tableToCsv(table, s.csvDelim[0], s.csvQuote[0], eols[s.csvEol], s.csvBoolsAsInts);
		newDocument(csv, L_TEXT);
		sci(SCI_SETEOLMODE, s.csvEol == 1 ? SC_EOL_CRLF : s.csvEol == 2 ? SC_EOL_CR : SC_EOL_LF);
	}
	catch (const std::exception& e) {
		message(std::string("Could not make a table from the JSON:\n") + e.what(), "JSON to CSV", GTK_MESSAGE_ERROR);
	}
}

void aboutDialog()
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK, "JsonTools for Notepad++ for Linux");
	gtk_window_set_title(GTK_WINDOW(d), "About JsonTools");
	gtk_message_dialog_format_secondary_markup(GTK_MESSAGE_DIALOG(d),
		"A C++/GTK reimplementation of <a href=\"https://github.com/molsonkiko/JsonToolsNppPlugin\">JsonTools</a> "
		"by Mark Johnston Olson (Apache License 2.0), following its version " JSONTOOLS_VERSION ".\n\n"
		"Lenient JSON/JSON5/JSON Lines parsing with syntax error reports, pretty-printing and compression, "
		"a tree viewer with RemesPath queries, JSON Schema validation, JSON to CSV and JSON to YAML.");
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

}  // namespace jtp
