// NppExport for Notepad++ for Linux: the plugin interface and the GTK parts (save dialog,
// clipboard, font metrics). Replaces upstream's NppExport.cpp; the exporters are upstream's.
#include "stdafx.h"
#include <PluginInterface.h>
#include <Notepad_plus_msgs.h>
#include <Scintilla.h>
#include <gtk/gtk.h>
#include <string>
#include <vector>
#include "ExportStructs.h"
#include "Exporter.h"
#include "HTMLExporter.h"
#include "RTFExporter.h"
#include "TXTExporter.h"

#ifndef NPPEXPORT_VERSION
#define NPPEXPORT_VERSION "0.4"
#endif

namespace {

constexpr int nbFunc = 7;
NppData g_npp;
FuncItem g_funcs[nbFunc];
CurrentScintillaData g_csd;
StyleData g_styles[NRSTYLES];

HWND curScintilla()
{
	int which = 0;
	::SendMessage(g_npp._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, reinterpret_cast<LPARAM>(&which));
	return which == 0 ? g_npp._scintillaMainHandle : g_npp._scintillaSecondHandle;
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

void error(const std::string& msg)
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK, "%s", msg.c_str());
	gtk_window_set_title(GTK_WINDOW(d), "NppExport");
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

std::string toUtf8(const wchar_t* w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

void readStyle(HWND sci, int id)
{
	StyleData& st = g_csd.styles[id];
	// Scintilla's font names can be longer than the exporters' 32-byte field; GTK names may
	// start with '!' (a Pango font)
	char font[256] = {};
	::SendMessage(sci, SCI_STYLEGETFONT, id, reinterpret_cast<LPARAM>(font));
	const char* f = font[0] == '!' ? font + 1 : font;
	g_strlcpy(st.fontString, *f ? f : "Monospace", sizeof st.fontString);
	g_csd.totalFontStringLength += (int)strlen(st.fontString);
	st.size = (int)::SendMessage(sci, SCI_STYLEGETSIZE, id, 0);
	st.bold = (int)::SendMessage(sci, SCI_STYLEGETBOLD, id, 0);
	st.italic = (int)::SendMessage(sci, SCI_STYLEGETITALIC, id, 0);
	st.underlined = (int)::SendMessage(sci, SCI_STYLEGETUNDERLINE, id, 0);
	st.fgColor = (int)::SendMessage(sci, SCI_STYLEGETFORE, id, 0);
	st.bgColor = (int)::SendMessage(sci, SCI_STYLEGETBACK, id, 0);
	st.eolExtend = ::SendMessage(sci, SCI_STYLEGETEOLFILLED, id, 0) != 0;
	st.fontIndex = 0;
	g_csd.usedStyles[id] = true;
}

// the styled text of the selection (selectionOnly, when there is one) or the whole document
void fillScintillaData(bool selectionOnly)
{
	delete[] g_csd.dataBuffer;
	g_csd.dataBuffer = nullptr;
	g_csd.styles = g_styles;
	HWND sci = curScintilla();
	Sci_Position start = 0, end = (Sci_Position)::SendMessage(sci, SCI_GETLENGTH, 0, 0);
	bool colourise = true;
	if (selectionOnly) {
		Sci_Position a = (Sci_Position)::SendMessage(sci, SCI_GETSELECTIONSTART, 0, 0);
		Sci_Position b = (Sci_Position)::SendMessage(sci, SCI_GETSELECTIONEND, 0, 0);
		if (a != b) { start = a; end = b; colourise = false; }
	}
	g_csd.hScintilla = sci;
	g_csd.nrChars = (long)(end - start);
	g_csd.tabSize = (int)::SendMessage(sci, SCI_GETTABWIDTH, 0, 0);
	g_csd.currentCodePage = (int)::SendMessage(sci, SCI_GETCODEPAGE, 0, 0);
	g_csd.dataBuffer = new char[(size_t)g_csd.nrChars * 2 + 2];
	if (colourise) ::SendMessage(sci, SCI_COLOURISE, start, end);
	Sci_TextRangeFull tr{{start, end}, g_csd.dataBuffer};
	::SendMessage(sci, SCI_GETSTYLEDTEXTFULL, 0, reinterpret_cast<LPARAM>(&tr));

	for (bool& u : g_csd.usedStyles) u = false;
	g_csd.totalFontStringLength = 0;
	g_csd.nrUsedStyles = 1;
	g_csd.nrStyleSwitches = 0;
	readStyle(sci, STYLE_DEFAULT);
	int prev = -1;
	for (long i = 0; i < g_csd.nrChars; ++i) {
		// styles past 127 would read as negative chars in the exporters: use the default style
		unsigned char s = (unsigned char)g_csd.dataBuffer[i * 2 + 1];
		if (s >= 128) { g_csd.dataBuffer[i * 2 + 1] = STYLE_DEFAULT; s = STYLE_DEFAULT; }
		if (s != prev) { prev = s; ++g_csd.nrStyleSwitches; }
		if (!g_csd.usedStyles[s]) {
			++g_csd.nrUsedStyles;
			readStyle(sci, s);
		}
	}
	// the RTF tab stops: the width of a space in the default font, in twips (1/1440 inch)
	int px = (int)::SendMessage(sci, SCI_TEXTWIDTH, STYLE_DEFAULT, reinterpret_cast<LPARAM>(" "));
	g_csd.twipsPerSpace = (px > 0 ? px : 8) * 1440 / 96;
}

std::string runExporter(Exporter& ex)
{
	ExportData ed{};
	ed.isClipboard = false;   // no CF_HTML header: Linux clipboards take plain HTML
	ed.csd = &g_csd;
	if (!ex.exportData(&ed) || !ed.hBuffer) return "";
	std::string out(static_cast<const char*>(ed.hBuffer), ed.bufferSize);
	GlobalFree(ed.hBuffer);
	return out;
}

std::string makeHtml() { HTMLExporter e; return runExporter(e); }
std::string makeRtf() { RTFExporter e; return runExporter(e); }
std::string plainText()
{
	std::string t;
	t.reserve((size_t)g_csd.nrChars);
	for (long i = 0; i < g_csd.nrChars; ++i) t += g_csd.dataBuffer[i * 2];
	return t;
}

// ---------------------------------------------------------------- files
std::string documentsDir()
{
	const char* x = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
	if (x && g_file_test(x, G_FILE_TEST_IS_DIR)) return x;
	std::string d = std::string(g_get_home_dir()) + "/Documents";
	return g_file_test(d.c_str(), G_FILE_TEST_IS_DIR) ? d : g_get_home_dir();
}

void exportToFile(bool html)
{
	fillScintillaData(false);
	wchar_t buf[4096] = {};
	::SendMessage(g_npp._nppHandle, NPPM_GETFULLCURRENTPATH, 4096, reinterpret_cast<LPARAM>(buf));
	std::string full = toUtf8(buf);
	::SendMessage(g_npp._nppHandle, NPPM_GETFILENAME, 4096, reinterpret_cast<LPARAM>(buf));
	std::string name = toUtf8(buf) + (html ? ".html" : ".rtf");
	bool onDisk = g_path_is_absolute(full.c_str()) && g_file_test(full.c_str(), G_FILE_TEST_EXISTS);

	GtkWidget* dlg = gtk_file_chooser_dialog_new(html ? "Export to HTML" : "Export to RTF", mainWindow(), GTK_FILE_CHOOSER_ACTION_SAVE,
	                                             "_Cancel", GTK_RESPONSE_CANCEL, "_Save", GTK_RESPONSE_ACCEPT, nullptr);
	gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
	gchar* dir = onDisk ? g_path_get_dirname(full.c_str()) : g_strdup(documentsDir().c_str());
	gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), dir);
	g_free(dir);
	gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), name.c_str());
	GtkFileFilter* f = gtk_file_filter_new();
	gtk_file_filter_set_name(f, html ? "HTML file (*.html)" : "RTF file (*.rtf)");
	gtk_file_filter_add_pattern(f, html ? "*.html" : "*.rtf");
	if (html) gtk_file_filter_add_pattern(f, "*.htm");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), f);
	GtkFileFilter* all = gtk_file_filter_new();
	gtk_file_filter_set_name(all, "All files");
	gtk_file_filter_add_pattern(all, "*");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), all);
	gchar* path = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT ? gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg)) : nullptr;
	gtk_widget_destroy(dlg);
	if (!path) return;
	std::string data = html ? makeHtml() : makeRtf();
	GError* e = nullptr;
	if (!g_file_set_contents(path, data.data(), (gssize)data.size(), &e)) {
		error(std::string("Error writing data to file:\n") + (e ? e->message : path));
		if (e) g_error_free(e);
	}
	g_free(path);
}

// ---------------------------------------------------------------- clipboard
struct ClipData { std::string html, rtf, text; };
ClipData* g_clip = nullptr;

enum { T_HTML, T_RTF, T_TEXT };

void clipGet(GtkClipboard*, GtkSelectionData* sel, guint info, gpointer p)
{
	auto* c = static_cast<ClipData*>(p);
	const std::string& s = info == T_HTML ? c->html : info == T_RTF ? c->rtf : c->text;
	if (info == T_TEXT) gtk_selection_data_set_text(sel, s.c_str(), (gint)s.size());
	else gtk_selection_data_set(sel, gtk_selection_data_get_target(sel), 8, reinterpret_cast<const guchar*>(s.data()), (gint)s.size());
}

void clipClear(GtkClipboard*, gpointer p)
{
	auto* c = static_cast<ClipData*>(p);
	if (c == g_clip) g_clip = nullptr;
	delete c;
}

void toClipboard(bool html, bool rtf, bool text)
{
	fillScintillaData(true);
	auto* c = new ClipData;
	std::vector<GtkTargetEntry> t;
	if (html) {
		c->html = makeHtml();
		t.push_back({(gchar*)"text/html", 0, T_HTML});
	}
	if (rtf) {
		c->rtf = makeRtf();
		for (const char* n : {"text/rtf", "application/rtf", "text/richtext"}) t.push_back({(gchar*)n, 0, T_RTF});
	}
	if (text) {
		c->text = plainText();
		for (const char* n : {"UTF8_STRING", "text/plain;charset=utf-8", "text/plain", "STRING", "TEXT"}) t.push_back({(gchar*)n, 0, T_TEXT});
	}
	GtkClipboard* cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
	if (!gtk_clipboard_set_with_data(cb, t.data(), (guint)t.size(), clipGet, clipClear, c)) {
		delete c;
		error("Failed setting clipboard data");
		return;
	}
	g_clip = c;
	gtk_clipboard_set_can_store(cb, t.data(), (gint)t.size());   // keep it after the editor closes
}

void doExportRTF() { exportToFile(false); }
void doExportHTML() { exportToFile(true); }
void doClipboardRTF() { toClipboard(false, true, false); }
void doClipboardHTML() { toClipboard(true, false, false); }
void doClipboardAll() { toClipboard(true, true, true); }

void doAbout()
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK, "NppExport " NPPEXPORT_VERSION);
	gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d),
		"Exports the document, or the selection, with its syntax colours to RTF or HTML, as a file "
		"or on the clipboard (\"Copy all formats\" puts HTML, RTF and plain text there together).\n\n"
		"Copy commands use the selection when there is one, otherwise the whole document.\n\n"
		"Upstream: github.com/chcg/NPP_ExportPlugin (GPL). Notepad++ for Linux port.");
	gtk_window_set_title(GTK_WINDOW(d), "About NppExport");
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

void add(int i, const wchar_t* name, PFUNCPLUGINCMD f)
{
	wcsncpy(g_funcs[i]._itemName, name, sizeof(g_funcs[i]._itemName) / sizeof(wchar_t) - 1);
	g_funcs[i]._pFunc = f;
	g_funcs[i]._init2Check = false;
	g_funcs[i]._pShKey = nullptr;
}

}  // namespace

extern "C" __declspec(dllexport) void setInfo(NppData d)
{
	g_npp = d;
	g_csd.styles = g_styles;
	add(0, L"&Export to RTF...", doExportRTF);
	add(1, L"&Export to HTML...", doExportHTML);
	add(2, L"&Copy RTF to clipboard", doClipboardRTF);
	add(3, L"&Copy HTML to clipboard", doClipboardHTML);
	add(4, L"&Copy all formats to clipboard", doClipboardAll);
	add(5, L"", nullptr);   // separator
	add(6, L"&About...", doAbout);
}
extern "C" __declspec(dllexport) const TCHAR* getName() { return TEXT("NppExport"); }
extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* n) { *n = nbFunc; return g_funcs; }
extern "C" __declspec(dllexport) void beNotified(SCNotification*) {}
extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) { return TRUE; }
extern "C" __declspec(dllexport) BOOL isUnicode() { return TRUE; }
