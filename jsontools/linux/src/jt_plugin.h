// JsonTools for Notepad++ for Linux: the plugin (menus, settings, editor access, panels).
// The JSON engine (jnode, json_parser, remespath, schema_validator, tabularizer, yaml_dump)
// is independent of Notepad++; this layer connects it to the editor with GTK panels/dialogs.
#pragma once

#include <windows.h>
#include <PluginInterface.h>
#include <Notepad_plus_msgs.h>
#include <Docking.h>
#include <gtk/gtk.h>
#include "jnode.h"
#include "json_parser.h"
#include <string>
#include <vector>

namespace jtp {

using namespace jt;

// ---------------------------------------------------------------- settings
struct Settings {
	// formatting
	int indent = 4;
	bool tabIndent = false;
	bool minimalWhitespaceCompression = true;
	bool rememberComments = false;
	bool sortKeys = true;
	PrintStyle prettyPrintStyle = PrintStyle::Google;
	// parsing
	Severity loggerLevel = Severity::NAN_INF;
	bool offerToShowLint = true;
	// misc
	int keyStyle = 0;                  // path to current position: 0 RemesPath, 1 Python, 2 JavaScript
	int maxSchemaValidationProblems = 100;
	int yamlIndent = 2;
	bool treeFollowsCaret = false;     // select the tree node at the caret when the tree is refreshed
	// JSON to CSV dialog (remembered)
	int csvStrategy = 0;               // 0 default, 1 full recursive, 2 no recursion, 3 stringify iterables
	std::string csvKeySep = ".";
	std::string csvDelim = ",";
	std::string csvQuote = "\"";
	int csvEol = 0;                    // 0 \n, 1 \r\n, 2 \r
	bool csvBoolsAsInts = false;
	std::string lastSchemaDir;

	void load();
	void save() const;
	FormatOptions prettyOptions(const std::string& eol) const;
};

extern Settings g_settings;
extern NppData g_npp;

// ---------------------------------------------------------------- editor access
HWND curScintilla();
LRESULT sci(UINT msg, WPARAM w = 0, LPARAM l = 0);
std::string docText();
std::string rangeText(size_t start, size_t end);
void replaceRange(size_t start, size_t end, const std::string& text);   // one undo action
std::string docEol();
bool selectionRange(size_t& start, size_t& end);   // false if nothing is selected
void gotoPos(size_t pos, size_t endPos = (size_t)-1);
void newDocument(const std::string& text, int langType);
uintptr_t currentBufferId();
GtkWindow* mainWindow();
void copyToClipboard(const std::string& s);
void message(const std::string& text, const std::string& title = "JsonTools", GtkMessageType type = GTK_MESSAGE_INFO);
bool askYesNo(const std::string& text, const std::string& title = "JsonTools");

// ---------------------------------------------------------------- parsing the document
struct DocJson {
	ParseResult pr;
	size_t offset = 0;        // where the parsed text starts in the document (selection start)
	bool fromSelection = false;
	bool jsonLines = false;
};
// parses the selection (if any) or the whole document; records the lint for the error panel
// and offers to show it (setting offer_to_show_lint). Returns false if there was a fatal error.
bool parseDocument(DocJson& out, bool jsonLines = false, bool quiet = false);

// ---------------------------------------------------------------- panels
struct ErrorRow {
	std::string severity;
	std::string message;
	int64_t pos;              // document position
	std::string path;
};
void showErrors(const std::vector<ErrorRow>& rows, const std::string& title, bool show = true);
void setLintErrors(const std::vector<Lint>& lint, size_t offset);
void showLastErrors();

void toggleTreeViewer();
void refreshTreeViewer();
bool treeViewerVisible();
void onBufferActivated();
void shutdownPanels();

// ---------------------------------------------------------------- dialogs
void settingsDialog();
void jsonToCsvDialog(const JP& json);
void aboutDialog();

// menu command indices (FuncItem order); the docked panels use these as their dlgID
enum Cmd {
	CMD_DOCS, CMD_SEP1,
	CMD_PRETTY, CMD_COMPRESS, CMD_PATH, CMD_CHECK_SYNTAX, CMD_SEP2,
	CMD_TREE, CMD_ERRORS, CMD_SEP3,
	CMD_SCHEMA, CMD_SEP4,
	CMD_TO_YAML, CMD_TO_CSV, CMD_SEP5,
	CMD_PARSE_JSONL, CMD_ARRAY_TO_JSONL, CMD_SEP6,
	CMD_DUMP_AS_JSON, CMD_DUMP_AS_RAW, CMD_SEP7,
	CMD_SETTINGS, CMD_ABOUT,
	CMD_COUNT
};
int cmdId(Cmd c);   // the Notepad++ command ID of a menu item

}  // namespace jtp
