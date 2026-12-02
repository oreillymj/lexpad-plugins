// JsonTools for Notepad++ for Linux: plugin interface, menu commands, settings, editor access.
#include "jt_plugin.h"
#include "remespath.h"
#include "schema_validator.h"
#include "tabularizer.h"
#include "yaml_dump.h"
#include <menuCmdID.h>
#include <npp_linux.h>
#include <glib/gstdio.h>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>

namespace jtp {

Settings g_settings;
NppData g_npp;

namespace {

FuncItem g_funcs[CMD_COUNT];
ShortcutKey g_keys[CMD_COUNT];
std::set<uintptr_t> g_jsonLinesBuffers;   // buffers the user parsed as JSON Lines

std::string toUtf8(const wchar_t* w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

std::string configPath()
{
	wchar_t dir[1024] = {};
	::SendMessage(g_npp._nppHandle, NPPM_GETPLUGINSCONFIGDIR, 1024, reinterpret_cast<LPARAM>(dir));
	std::string d = toUtf8(dir);
	if (d.empty()) d = (g_getenv("NPP_HOME") && *g_getenv("NPP_HOME") ? std::string(g_getenv("NPP_HOME")) : std::string(g_get_home_dir()) + "/.notepadpp-linux") + "/plugins/config";
	g_mkdir_with_parents(d.c_str(), 0755);
	return d + "/JsonTools.ini";
}

}  // namespace

// ---------------------------------------------------------------- settings
void Settings::load()
{
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, configPath().c_str(), G_KEY_FILE_NONE, nullptr)) {
		auto i = [&](const char* k, int& v) { GError* e = nullptr; int x = g_key_file_get_integer(kf, "JsonTools", k, &e); if (!e) v = x; else g_error_free(e); };
		auto b = [&](const char* k, bool& v) { GError* e = nullptr; gboolean x = g_key_file_get_boolean(kf, "JsonTools", k, &e); if (!e) v = x; else g_error_free(e); };
		auto s = [&](const char* k, std::string& v) { gchar* x = g_key_file_get_string(kf, "JsonTools", k, nullptr); if (x) { v = x; g_free(x); } };
		int style = (int)prettyPrintStyle, logger = (int)loggerLevel;
		i("indent_pretty_print", indent);
		b("tab_indent_pretty_print", tabIndent);
		b("minimal_whitespace_compression", minimalWhitespaceCompression);
		b("remember_comments", rememberComments);
		b("sort_keys", sortKeys);
		i("pretty_print_style", style);
		i("logger_level", logger);
		b("offer_to_show_lint", offerToShowLint);
		i("key_style", keyStyle);
		i("max_schema_validation_problems", maxSchemaValidationProblems);
		i("yaml_indent", yamlIndent);
		b("tree_follows_caret", treeFollowsCaret);
		i("csv_strategy", csvStrategy);
		s("csv_key_sep", csvKeySep);
		s("csv_delimiter", csvDelim);
		s("csv_quote", csvQuote);
		i("csv_eol", csvEol);
		b("csv_bools_as_ints", csvBoolsAsInts);
		s("last_schema_dir", lastSchemaDir);
		if (style >= (int)PrintStyle::Google && style <= (int)PrintStyle::PPrint) prettyPrintStyle = (PrintStyle)style;
		if (logger >= 0 && logger <= (int)Severity::BAD) loggerLevel = (Severity)logger;
		indent = std::max(0, std::min(indent, 16));
		yamlIndent = std::max(1, std::min(yamlIndent, 16));
	}
	g_key_file_free(kf);
}

void Settings::save() const
{
	GKeyFile* kf = g_key_file_new();
	const char* g = "JsonTools";
	g_key_file_set_integer(kf, g, "indent_pretty_print", indent);
	g_key_file_set_boolean(kf, g, "tab_indent_pretty_print", tabIndent);
	g_key_file_set_boolean(kf, g, "minimal_whitespace_compression", minimalWhitespaceCompression);
	g_key_file_set_boolean(kf, g, "remember_comments", rememberComments);
	g_key_file_set_boolean(kf, g, "sort_keys", sortKeys);
	g_key_file_set_integer(kf, g, "pretty_print_style", (int)prettyPrintStyle);
	g_key_file_set_integer(kf, g, "logger_level", (int)loggerLevel);
	g_key_file_set_boolean(kf, g, "offer_to_show_lint", offerToShowLint);
	g_key_file_set_integer(kf, g, "key_style", keyStyle);
	g_key_file_set_integer(kf, g, "max_schema_validation_problems", maxSchemaValidationProblems);
	g_key_file_set_integer(kf, g, "yaml_indent", yamlIndent);
	g_key_file_set_boolean(kf, g, "tree_follows_caret", treeFollowsCaret);
	g_key_file_set_integer(kf, g, "csv_strategy", csvStrategy);
	g_key_file_set_string(kf, g, "csv_key_sep", csvKeySep.c_str());
	g_key_file_set_string(kf, g, "csv_delimiter", csvDelim.c_str());
	g_key_file_set_string(kf, g, "csv_quote", csvQuote.c_str());
	g_key_file_set_integer(kf, g, "csv_eol", csvEol);
	g_key_file_set_boolean(kf, g, "csv_bools_as_ints", csvBoolsAsInts);
	g_key_file_set_string(kf, g, "last_schema_dir", lastSchemaDir.c_str());
	g_key_file_save_to_file(kf, configPath().c_str(), nullptr);
	g_key_file_free(kf);
}

FormatOptions Settings::prettyOptions(const std::string& eol) const
{
	FormatOptions fo;
	fo.style = prettyPrintStyle;
	fo.sortKeys = sortKeys;
	fo.indent = tabIndent ? 1 : indent;
	fo.useTabs = tabIndent;
	fo.eol = eol;
	return fo;
}

// ---------------------------------------------------------------- editor access
HWND curScintilla()
{
	int which = 0;
	::SendMessage(g_npp._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, reinterpret_cast<LPARAM>(&which));
	return which == 0 ? g_npp._scintillaMainHandle : g_npp._scintillaSecondHandle;
}

LRESULT sci(UINT msg, WPARAM w, LPARAM l) { return ::SendMessage(curScintilla(), msg, w, l); }

std::string docText()
{
	size_t len = (size_t)sci(SCI_GETLENGTH);
	std::string s(len + 1, '\0');
	sci(SCI_GETTEXT, len + 1, reinterpret_cast<LPARAM>(&s[0]));
	s.resize(len);
	return s;
}

std::string rangeText(size_t start, size_t end)
{
	if (end <= start) return "";
	std::string s(end - start + 1, '\0');
	Sci_TextRangeFull tr;
	tr.chrg.cpMin = (Sci_Position)start;
	tr.chrg.cpMax = (Sci_Position)end;
	tr.lpstrText = &s[0];
	sci(SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&tr));
	s.resize(end - start);
	return s;
}

void replaceRange(size_t start, size_t end, const std::string& text)
{
	sci(SCI_BEGINUNDOACTION);
	sci(SCI_SETTARGETRANGE, start, end);
	sci(SCI_REPLACETARGET, text.size(), reinterpret_cast<LPARAM>(text.c_str()));
	sci(SCI_ENDUNDOACTION);
}

std::string docEol()
{
	switch (sci(SCI_GETEOLMODE)) {
		case SC_EOL_CRLF: return "\r\n";
		case SC_EOL_CR: return "\r";
		default: return "\n";
	}
}

bool selectionRange(size_t& start, size_t& end)
{
	start = (size_t)sci(SCI_GETSELECTIONSTART);
	end = (size_t)sci(SCI_GETSELECTIONEND);
	return end > start;
}

void gotoPos(size_t pos, size_t endPos)
{
	size_t len = (size_t)sci(SCI_GETLENGTH);
	pos = std::min(pos, len);
	sci(SCI_GOTOPOS, pos);
	if (endPos != (size_t)-1 && endPos > pos) sci(SCI_SETSEL, pos, std::min(endPos, len));
	sci(SCI_SCROLLCARET);
}

void newDocument(const std::string& text, int langType)
{
	::SendMessage(g_npp._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FILE_NEW);
	sci(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str()));
	::SendMessage(g_npp._nppHandle, NPPM_SETCURRENTLANGTYPE, 0, langType);
}

uintptr_t currentBufferId()
{
	return (uintptr_t)::SendMessage(g_npp._nppHandle, NPPM_GETCURRENTBUFFERID, 0, 0);
}

GtkWindow* mainWindow()
{
	GtkWidget* w = static_cast<GtkWidget*>(g_npp._nppHandle);
	if (w && GTK_IS_WIDGET(w)) {
		GtkWidget* top = gtk_widget_get_toplevel(w);
		if (GTK_IS_WINDOW(top)) return GTK_WINDOW(top);
	}
	return nullptr;
}

void copyToClipboard(const std::string& s)
{
	gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), s.c_str(), (gint)s.size());
}

void message(const std::string& text, const std::string& title, GtkMessageType type)
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, type, GTK_BUTTONS_OK, "%s", text.c_str());
	gtk_window_set_title(GTK_WINDOW(d), title.c_str());
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

bool askYesNo(const std::string& text, const std::string& title)
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_YES_NO, "%s", text.c_str());
	gtk_window_set_title(GTK_WINDOW(d), title.c_str());
	bool yes = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_YES;
	gtk_widget_destroy(d);
	return yes;
}

// ---------------------------------------------------------------- parsing
bool parseDocument(DocJson& out, bool jsonLines, bool quiet)
{
	size_t s, e;
	std::string text;
	out.fromSelection = selectionRange(s, e);
	if (out.fromSelection) { text = rangeText(s, e); out.offset = s; }
	else { text = docText(); out.offset = 0; }
	ParserOptions po;
	po.loggerLevel = g_settings.loggerLevel;
	po.rememberComments = g_settings.rememberComments;
	out.jsonLines = jsonLines || (!out.fromSelection && g_jsonLinesBuffers.count(currentBufferId()));
	out.pr = out.jsonLines ? parseJsonLines(text, po) : parseJson(text, po);
	setLintErrors(out.pr.lint, out.offset);
	if (out.pr.fatal) {
		if (!quiet) {
			const Lint* f = nullptr;
			for (auto& l : out.pr.lint) if (l.severity == Severity::FATAL) f = &l;
			std::string where;
			if (f) {
				size_t pos = out.offset + (size_t)f->pos;
				where = " at line " + std::to_string(sci(SCI_LINEFROMPOSITION, pos) + 1) + " (position " + std::to_string(pos) + ")";
				gotoPos(pos);
			}
			message("Could not parse the JSON" + where + ":\n" + (f ? f->message : std::string("unknown error")), "JsonTools: fatal error", GTK_MESSAGE_ERROR);
			showLastErrors();
		}
		return false;
	}
	if (!quiet && !out.pr.lint.empty() && g_settings.offerToShowLint) {
		if (askYesNo("There were " + std::to_string(out.pr.lint.size()) + " syntax errors in the document. Would you like to see them?\n"
		             "(You can turn off these prompts in the settings: offer_to_show_lint)"))
			showLastErrors();
	}
	return true;
}

namespace {

// ---------------------------------------------------------------- commands
void reformat(bool pretty)
{
	DocJson d;
	if (!parseDocument(d)) return;
	std::string eol = docEol();
	std::string out;
	FormatOptions fo = g_settings.prettyOptions(eol);
	if (d.jsonLines) {
		// keep JSON Lines one document per line
		for (auto& el : d.pr.json->arr) out += (g_settings.minimalWhitespaceCompression ? toString(*el, g_settings.sortKeys, ":", ",") : toString(*el, g_settings.sortKeys)) + eol;
	}
	else if (pretty) {
		out = g_settings.rememberComments ? formatWithComments(*d.pr.json, d.pr.comments, fo) : format(*d.pr.json, fo);
	}
	else if (g_settings.rememberComments) {
		fo.style = PrintStyle::Compact;
		out = formatWithComments(*d.pr.json, d.pr.comments, fo);
	}
	else out = g_settings.minimalWhitespaceCompression ? toString(*d.pr.json, g_settings.sortKeys, ":", ",") : toString(*d.pr.json, g_settings.sortKeys);
	size_t s = d.offset, e = d.fromSelection ? (size_t)sci(SCI_GETSELECTIONEND) : (size_t)sci(SCI_GETLENGTH);
	replaceRange(s, e, out);
	if (d.fromSelection) sci(SCI_SETSEL, s, s + out.size());
	if (treeViewerVisible()) refreshTreeViewer();
}

// the deepest node at document position pos (relative to the parsed text), and its path
std::string pathAt(const JP& root, size_t pos, const std::string& text)
{
	std::string path;
	JP cur = root;
	while (cur && cur->isIterable() && cur->length()) {
		std::vector<std::pair<std::string, JP>> kids;   // key ("" for arrays) and child
		if (cur->type == ARR) for (size_t k = 0; k < cur->arr.size(); ++k) kids.push_back({ std::to_string(k), cur->arr[k] });
		else kids = cur->obj.items;
		// the last child that starts at or before pos; but if pos is on the next member's key
		// (before its value, with a ':' and no ',' in between), that member
		long pick = -1;
		for (size_t k = 0; k < kids.size(); ++k) if ((size_t)kids[k].second->position <= pos) pick = (long)k;
		if (cur->type == OBJ) {
			size_t next = pick + 1;
			if (next < kids.size()) {
				size_t np = (size_t)kids[next].second->position;
				std::string between = np > pos && np <= text.size() ? text.substr(pos, np - pos) : "";
				if (between.find(':') != std::string::npos && between.find_first_of(",[{") == std::string::npos) pick = (long)next;
			}
		}
		if (pick < 0) break;
		// stay at this level if pos is past the end of the picked child (e.g. on the closing bracket)
		const auto& kv = kids[(size_t)pick];
		path += cur->type == ARR ? "[" + kv.first + "]" : formatKey(kv.first, g_settings.keyStyle);
		cur = kv.second;
	}
	return path;
}

void pathToCurrentPosition()
{
	DocJson d;
	if (!parseDocument(d, false, true)) { message("The document isn't valid JSON, so there is no path to the current position.", "JsonTools", GTK_MESSAGE_WARNING); return; }
	size_t caret = (size_t)sci(SCI_GETCURRENTPOS);
	if (caret < d.offset) { message("The caret is outside the selected JSON."); return; }
	std::string text = d.fromSelection ? rangeText(d.offset, (size_t)sci(SCI_GETSELECTIONEND)) : docText();
	std::string path = pathAt(d.pr.json, caret - d.offset, text);
	if (path.empty()) path = g_settings.keyStyle == 0 ? "@" : "";
	copyToClipboard(path);
	message("Path to the current position (copied to the clipboard):\n\n" + path);
}

void checkSyntax()
{
	DocJson d;
	ParserOptions po;
	bool ok = parseDocument(d, false, true);
	if (!ok) { showLastErrors(); return; }
	if (d.pr.lint.empty()) {
		// what the "Syntax problems to report" setting lets through without a report
		static const char* allowed[] = {
			"Nothing is let through: anything that isn't strict JSON would have been reported.",
			"Control characters in strings are not reported.",
			"NaN, Infinity and control characters in strings are not reported.",
			"Comments, NaN, Infinity and control characters in strings are not reported.",
			"Anything that is valid JSON5 (comments, unquoted keys, single quotes, trailing commas, NaN...) is not reported.",
			"Only fatal errors are reported.",
		};
		int lv = std::max(0, std::min((int)g_settings.loggerLevel, 5));
		message(std::string("No syntax errors were found.\n\n") + allowed[lv] +
		        "\n(Change this in JsonTools > Settings > Syntax problems to report.)");
	}
	else showLastErrors();
}

void validateSchema()
{
	DocJson d;
	if (!parseDocument(d)) return;
	GtkWidget* fc = gtk_file_chooser_dialog_new("Choose a JSON schema", mainWindow(), GTK_FILE_CHOOSER_ACTION_OPEN,
		"_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, nullptr);
	if (!g_settings.lastSchemaDir.empty()) gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(fc), g_settings.lastSchemaDir.c_str());
	GtkFileFilter* f = gtk_file_filter_new();
	gtk_file_filter_set_name(f, "JSON schemas (*.json)");
	gtk_file_filter_add_pattern(f, "*.json");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(fc), f);
	GtkFileFilter* all = gtk_file_filter_new();
	gtk_file_filter_set_name(all, "All files");
	gtk_file_filter_add_pattern(all, "*");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(fc), all);
	std::string file;
	if (gtk_dialog_run(GTK_DIALOG(fc)) == GTK_RESPONSE_ACCEPT) {
		gchar* fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(fc));
		if (fn) { file = fn; g_free(fn); }
		gchar* dir = gtk_file_chooser_get_current_folder(GTK_FILE_CHOOSER(fc));
		if (dir) { g_settings.lastSchemaDir = dir; g_free(dir); }
	}
	gtk_widget_destroy(fc);
	if (file.empty()) return;
	auto load = [](const std::string& path) -> JP {
		gchar* contents = nullptr;
		gsize n = 0;
		if (!g_file_get_contents(path.c_str(), &contents, &n, nullptr)) return nullptr;
		std::string s(contents, n);
		g_free(contents);
		ParserOptions po;
		po.loggerLevel = Severity::FATAL;
		ParseResult pr = parseJson(s, po);
		return pr.fatal ? nullptr : pr.json;
	};
	JP schema = load(file);
	if (!schema) { message("Could not read the schema " + file + " as JSON.", "JsonTools", GTK_MESSAGE_ERROR); return; }
	std::vector<SchemaError> errs;
	bool ok;
	try {
		SchemaValidator v(schema, load, file);
		ok = v.validate(d.pr.json, errs, (size_t)std::max(1, g_settings.maxSchemaValidationProblems));
	}
	catch (const std::exception& e) { message(std::string("The schema could not be used:\n") + e.what(), "JsonTools", GTK_MESSAGE_ERROR); return; }
	gchar* base = g_path_get_basename(file.c_str());
	std::string name = base;
	g_free(base);
	if (ok) {
		showErrors({}, "Schema validation: " + name, false);
		message("The JSON validates under the schema " + name + ".");
		return;
	}
	std::vector<ErrorRow> rows;
	for (auto& e : errs) rows.push_back({ "SCHEMA", e.message, (int64_t)d.offset + e.pos, e.path });
	showErrors(rows, "Schema validation: " + name);
	gotoPos(d.offset + (size_t)errs[0].pos);
}

void toYaml()
{
	DocJson d;
	if (!parseDocument(d)) return;
	newDocument(dumpYaml(*d.pr.json, g_settings.yamlIndent, docEol()), L_YAML);
}

void toCsv()
{
	DocJson d;
	if (!parseDocument(d)) return;
	jsonToCsvDialog(d.pr.json);
}

void parseJsonLinesCmd()
{
	// the reverse of Array to JSON Lines: a new document with the lines as a JSON array
	uintptr_t buf = currentBufferId();
	DocJson d;
	if (!parseDocument(d, true)) return;
	g_jsonLinesBuffers.insert(buf);   // the tree viewer and formatting treat this buffer as JSON Lines
	newDocument(format(*d.pr.json, g_settings.prettyOptions(docEol())), L_JSON);
	if (treeViewerVisible()) refreshTreeViewer();
}

void arrayToJsonLines()
{
	DocJson d;
	if (!parseDocument(d)) return;
	if (d.pr.json->type != ARR) { message("Only an array can be converted to JSON Lines.", "JsonTools", GTK_MESSAGE_WARNING); return; }
	std::string eol = docEol(), out;
	for (auto& el : d.pr.json->arr) out += (g_settings.minimalWhitespaceCompression ? toString(*el, g_settings.sortKeys, ":", ",") : toString(*el, g_settings.sortKeys)) + eol;
	newDocument(out, L_JSON);
}

void dumpAsJsonString()
{
	size_t s, e;
	bool sel = selectionRange(s, e);
	if (!sel) { s = 0; e = (size_t)sci(SCI_GETLENGTH); }
	std::string out = strToString(rangeText(s, e), true);
	replaceRange(s, e, out);
	sci(SCI_SETSEL, s, s + out.size());
}

void dumpAsRawText()
{
	size_t s, e;
	bool sel = selectionRange(s, e);
	if (!sel) { s = 0; e = (size_t)sci(SCI_GETLENGTH); }
	ParserOptions po;
	po.loggerLevel = Severity::FATAL;
	ParseResult pr = parseJson(rangeText(s, e), po);
	if (pr.fatal || pr.json->type != STR) {
		message(sel ? "The selection is not a JSON string." : "The document is not a JSON string.", "JsonTools", GTK_MESSAGE_WARNING);
		return;
	}
	replaceRange(s, e, pr.json->s);
	sci(SCI_SETSEL, s, s + pr.json->s.size());
}

void openDocs()
{
	g_app_info_launch_default_for_uri("https://github.com/molsonkiko/JsonToolsNppPlugin/blob/main/docs/README.md", nullptr, nullptr);
}

void cmdDocs() { openDocs(); }
void cmdPretty() { reformat(true); }
void cmdCompress() { reformat(false); }
void cmdPath() { pathToCurrentPosition(); }
void cmdCheck() { checkSyntax(); }
void cmdTree() { toggleTreeViewer(); }
void cmdErrors() { showLastErrors(); }
void cmdSchema() { validateSchema(); }
void cmdYaml() { toYaml(); }
void cmdCsv() { toCsv(); }
void cmdParseJsonl() { parseJsonLinesCmd(); }
void cmdArrayToJsonl() { arrayToJsonLines(); }
void cmdDumpJson() { dumpAsJsonString(); }
void cmdDumpRaw() { dumpAsRawText(); }
void cmdSettings() { settingsDialog(); }
void cmdAbout() { aboutDialog(); }

void setItem(Cmd c, const wchar_t* name, PFUNCPLUGINCMD f, bool ctrl = false, bool alt = false, bool shift = false, unsigned char key = 0)
{
	FuncItem& it = g_funcs[c];
	wcsncpy(it._itemName, name, sizeof(it._itemName) / sizeof(wchar_t) - 1);
	it._pFunc = f;
	it._init2Check = false;
	if (key) {
		g_keys[c] = ShortcutKey{ ctrl, alt, shift, key };
		it._pShKey = &g_keys[c];
	}
}

void initMenu()
{
	setItem(CMD_DOCS, L"&Documentation", cmdDocs);
	setItem(CMD_PRETTY, L"&Pretty-print current JSON file", cmdPretty, true, true, true, 'P');
	setItem(CMD_COMPRESS, L"&Compress current JSON file", cmdCompress, true, true, true, 'C');
	setItem(CMD_PATH, L"Path to current p&osition", cmdPath, true, true, true, 'L');
	setItem(CMD_CHECK_SYNTAX, L"Check JSON s&yntax now", cmdCheck);
	setItem(CMD_TREE, L"Open &JSON tree viewer", cmdTree, true, true, true, 'J');
	setItem(CMD_ERRORS, L"Show &most recent syntax errors", cmdErrors);
	setItem(CMD_SCHEMA, L"&Validate JSON against JSON schema", cmdSchema);
	setItem(CMD_TO_YAML, L"JSON to &YAML", cmdYaml);
	setItem(CMD_TO_CSV, L"JSON to CS&V", cmdCsv);
	setItem(CMD_PARSE_JSONL, L"JSON Li&nes to array", cmdParseJsonl);
	setItem(CMD_ARRAY_TO_JSONL, L"&Array to JSON Lines", cmdArrayToJsonl);
	setItem(CMD_DUMP_AS_JSON, L"D&ump selected text as JSON string(s)", cmdDumpJson);
	setItem(CMD_DUMP_AS_RAW, L"Dump JSON string(s) as ra&w text", cmdDumpRaw);
	setItem(CMD_SETTINGS, L"&Settings", cmdSettings);
	setItem(CMD_ABOUT, L"A&bout", cmdAbout);
	// separators: an empty name and no function
}

}  // namespace

int cmdId(Cmd c) { return g_funcs[c]._cmdID; }

}  // namespace jtp

// ================================================================ plugin interface
extern "C" __declspec(dllexport) void setInfo(NppData data)
{
	jtp::g_npp = data;
	jtp::g_settings.load();
	jtp::initMenu();
}

extern "C" __declspec(dllexport) const wchar_t* getName() { return L"JsonTools"; }

extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* n)
{
	*n = jtp::CMD_COUNT;
	return jtp::g_funcs;
}

extern "C" __declspec(dllexport) void beNotified(SCNotification* n)
{
	switch (n->nmhdr.code) {
		case NPPN_BUFFERACTIVATED:
			jtp::onBufferActivated();
			break;
		case NPPN_SHUTDOWN:
			jtp::g_settings.save();
			jtp::shutdownPanels();
			break;
		default: break;
	}
}

extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) { return TRUE; }

extern "C" __declspec(dllexport) BOOL isUnicode() { return TRUE; }
