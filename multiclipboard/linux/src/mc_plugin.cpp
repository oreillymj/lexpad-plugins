// MultiClipboard for Notepad++ for Linux (GTK), after LoonyChewy's MultiClipboard 2.1 for
// Notepad++ (GPL v2 or later): keeps the most recently copied texts and pastes them back.
//
//  - the list: text copied in Notepad++ and, optionally, in other programs (all of it, or only
//    what is pasted into Notepad++); rectangular (column) copies stay rectangular
//  - MultiClipboard Paste (Ctrl+Shift+V): a menu of the list at the caret, numbered 1-9, 0, A...,
//    or (option) cyclic paste: each Ctrl+Shift+V replaces the pasted text with the next item,
//    releasing Ctrl keeps it
//  - MultiClip Viewer: a docked panel with the list and an editor for the selected
//    item; double-click or drag an item into the document to paste it; move, delete, paste all,
//    copy to the system clipboard
//  - options: list size, auto-copy of the text selection, middle-click paste (Shift+middle click
//    for the menu), large text limits, paste-all order and separator, keeping the list between
//    sessions
#include <windows.h>
#include <PluginInterface.h>
#include <Notepad_plus_msgs.h>
#include <Docking.h>
#include <npp_linux.h>
#include <Scintilla.h>
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <glib/gstdio.h>
#include <algorithm>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#ifndef MULTICLIPBOARD_VERSION
#define MULTICLIPBOARD_VERSION "2.1"
#endif

namespace {

// ---------------------------------------------------------------- state
struct Item {
	std::string text;
	bool rect = false;   // a rectangular (column mode) selection
};

struct Settings {
	int maxItems = 10;
	bool saveSession = false;
	bool copyFromOther = false, onlyWhenPasted = false;
	bool ignoreLarge = false;
	int largeSize = 10000;
	bool usePasteMenu = true, numbered = true;
	int menuWidth = 40;
	bool middleClick = false;
	bool autoCopy = false;
	bool noEditLarge = true;
	int noEditLargeSize = 10000, largeDisplay = 2048;
	bool pasteAllReverse = true, pasteAllNewline = true;
} g_set;

enum Cmd { CMD_VIEWER, CMD_PASTE, CMD_OPTIONS, CMD_SEP, CMD_ABOUT, CMD_COUNT };

NppData g_npp;
FuncItem g_funcs[CMD_COUNT];

ShortcutKey g_keyPaste{true, false, true, 'V'};    // Ctrl+Shift+V
std::deque<Item> g_list;
bool g_ready = false;
bool g_settingClipboard = false;    // we are putting text on the clipboard ourselves
std::string g_pendingOther;         // copied in another program, kept until pasted (option)
bool g_havePendingOther = false;

void refreshViewer();

// ---------------------------------------------------------------- helpers
std::string toUtf8(const wchar_t* w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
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

HWND curSci()
{
	int which = 0;
	::SendMessage(g_npp._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, reinterpret_cast<LPARAM>(&which));
	return which == 0 ? g_npp._scintillaMainHandle : g_npp._scintillaSecondHandle;
}

LRESULT sci(UINT msg, WPARAM w = 0, LPARAM l = 0) { return ::SendMessage(curSci(), msg, w, l); }

GtkWidget* sciWidget()
{
	return reinterpret_cast<GtkWidget*>(::SendMessage(g_npp._nppHandle, NPPM_LINUX_SCINTILLAWIDGET, (WPARAM)-1, 0));
}

int cmdId(Cmd c) { return g_funcs[c]._cmdID; }

std::string configDir()
{
	wchar_t dir[1024] = {};
	::SendMessage(g_npp._nppHandle, NPPM_GETPLUGINSCONFIGDIR, 1024, reinterpret_cast<LPARAM>(dir));
	std::string d = toUtf8(dir);
	if (d.empty()) {
		const char* h = g_getenv("NPP_HOME");
		d = (h && *h ? std::string(h) : std::string(g_get_home_dir()) + "/.notepadpp-linux") + "/plugins/config";
	}
	g_mkdir_with_parents(d.c_str(), 0755);
	return d;
}

std::string docEol()
{
	switch (sci(SCI_GETEOLMODE)) {
	case SC_EOL_CRLF: return "\r\n";
	case SC_EOL_CR: return "\r";
	default: return "\n";
	}
}

// the text's lines, whatever their line endings
std::vector<std::string> splitLines(const std::string& t)
{
	std::vector<std::string> out;
	std::string cur;
	for (size_t i = 0; i < t.size(); ++i) {
		if (t[i] == '\r' || t[i] == '\n') {
			out.push_back(cur);
			cur.clear();
			if (t[i] == '\r' && i + 1 < t.size() && t[i + 1] == '\n') ++i;
		} else cur += t[i];
	}
	out.push_back(cur);
	return out;
}

std::string withEol(const std::string& t, const std::string& eol)
{
	std::vector<std::string> lines = splitLines(t);
	std::string r;
	for (size_t i = 0; i < lines.size(); ++i) {
		if (i) r += eol;
		r += lines[i];
	}
	return r;
}

// text compared without carriage returns or trailing line ends (a rectangular copy ends in one)
std::string comparable(std::string s)
{
	s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
	while (!s.empty() && s.back() == '\n') s.pop_back();
	return s;
}

// the current editor's selected text (all selections), as a copy would put it on the clipboard
std::string selectedText()
{
	Sci_Position n = (Sci_Position)sci(SCI_GETSELTEXT, 0, 0);
	if (n <= 0) return "";
	std::string s((size_t)n + 1, '\0');
	sci(SCI_GETSELTEXT, 0, reinterpret_cast<LPARAM>(&s[0]));
	s.resize(strlen(s.c_str()));
	return comparable(s);
}

std::string g_lastCut;   // the text last deleted in an editor (a cut), for recognising it

// ---------------------------------------------------------------- the list
void addItem(const Item& it)
{
	if (it.text.empty()) return;
	if (g_set.ignoreLarge && (int)it.text.size() > g_set.largeSize) return;
	for (const Item& x : g_list)
		if (x.text == it.text) return;   // already there: no double entry
	g_list.push_front(it);
	while ((int)g_list.size() > std::max(1, g_set.maxItems)) g_list.pop_back();
	refreshViewer();
}

// a pasted item moves to the top of the list
void toFront(size_t i)
{
	if (i == 0 || i >= g_list.size()) return;
	Item it = g_list[i];
	g_list.erase(g_list.begin() + (long)i);
	g_list.push_front(it);
	refreshViewer();
}

// ---------------------------------------------------------------- the system clipboard
struct ClipData { std::string data; };

void clipGet(GtkClipboard*, GtkSelectionData* sel, guint, gpointer p)
{
	auto* c = static_cast<ClipData*>(p);
	gtk_selection_data_set(sel, gtk_selection_data_get_target(sel), 8, reinterpret_cast<const guchar*>(c->data.data()), (gint)c->data.size());
}
void clipClear(GtkClipboard*, gpointer p) { delete static_cast<ClipData*>(p); }

void setSystemClipboard(const Item& it)
{
	// Scintilla marks a rectangular selection with "\n\0" at the end of the text
	auto* c = new ClipData{it.text};
	if (it.rect) {
		if (c->data.empty() || c->data.back() != '\n') c->data += '\n';
		c->data += '\0';
	}
	static GtkTargetEntry targets[] = {
		{(gchar*)"UTF8_STRING", 0, 0}, {(gchar*)"text/plain;charset=utf-8", 0, 0}, {(gchar*)"text/plain", 0, 0},
		{(gchar*)"STRING", 0, 0}, {(gchar*)"TEXT", 0, 0},
	};
	g_settingClipboard = true;
	if (!gtk_clipboard_set_with_data(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), targets, G_N_ELEMENTS(targets), clipGet, clipClear, c))
		delete c;
	g_settingClipboard = false;
}

// The clipboard is read a moment after it changes, once: under Wayland a newer clipboard (a second
// copy, or the one GNOME offers again each time the window is focused) cancels a read still under
// way, and GTK warns "error reading selection buffer: Operation was cancelled".
const guint kReadDelayMs = 150;
guint g_readTimer = 0;
bool g_readFromOther = false;          // the latest change was made by another program
std::string g_selectionAtChange;       // the editor's selection when it changed (a copy's text)

void gotClipboard(GtkClipboard*, GtkSelectionData* sel, gpointer fromOther)
{
	if (!sel || gtk_selection_data_get_length(sel) <= 0) return;
	const char* data = reinterpret_cast<const char*>(gtk_selection_data_get_data(sel));
	int len = gtk_selection_data_get_length(sel);
	Item it;
	it.rect = len > 2 && data[len - 1] == 0 && data[len - 2] == '\n';
	it.text.assign(data, (size_t)(it.rect ? len - 1 : len));
	if (it.rect && !it.text.empty() && it.text.back() == '\n') {
		it.text.pop_back();
		if (!it.text.empty() && it.text.back() == '\r') it.text.pop_back();
	}
	size_t nul = it.text.find('\0');
	if (nul != std::string::npos) it.text.resize(nul);
	if (!g_utf8_validate(it.text.c_str(), (gssize)it.text.size(), nullptr)) return;
	// not seen as ours by the windowing system, but the selection just copied or the text just
	// cut in the editor: copied in Notepad++ after all
	if (fromOther && !it.text.empty()) {
		std::string c = comparable(it.text);
		if (c == g_selectionAtChange || c == selectedText() || c == g_lastCut) fromOther = nullptr;
	}
	if (g_getenv("NPP_DEBUG")) g_printerr("MultiClipboard: clipboard text (%zu bytes) %s\n", it.text.size(), fromOther ? "from another program" : "copied in Notepad++");
	if (fromOther && !g_set.copyFromOther) return;
	if (fromOther && g_set.onlyWhenPasted) {
		g_pendingOther = it.text;
		g_havePendingOther = true;
		return;
	}
	addItem(it);
}

// whether this program owns the clipboard: the event's owner window (X11) or, as Wayland's
// owner-change events carry no window, the display's record of the selection owner
bool ownClipboard(GdkEventOwnerChange* e)
{
	if (e && e->owner) return true;
	GdkDisplay* d = gdk_display_get_default();
	return d && gdk_selection_owner_get_for_display(d, GDK_SELECTION_CLIPBOARD) != nullptr;
}

void onOwnerChange(GtkClipboard* cb, GdkEventOwnerChange* e, gpointer)
{
	if (g_settingClipboard || !g_ready) return;
	bool fromOther = !ownClipboard(e);
	if (g_getenv("NPP_DEBUG"))
		g_printerr("MultiClipboard: clipboard changed (event owner %p, display owner %p)\n", e ? (void*)e->owner : nullptr,
		           (void*)gdk_selection_owner_get_for_display(gdk_display_get_default(), GDK_SELECTION_CLIPBOARD));
	g_havePendingOther = false;
	// the text is read either way (a copy in Notepad++ is recognised by its text too), after a pause
	// so that quick successive changes make one read; the selection is the one copied now
	g_readFromOther = fromOther;
	g_selectionAtChange = selectedText();
	if (g_readTimer) g_source_remove(g_readTimer);
	g_readTimer = g_timeout_add(kReadDelayMs, [](gpointer c) -> gboolean {
		g_readTimer = 0;
		gtk_clipboard_request_contents(GTK_CLIPBOARD(c), gdk_atom_intern_static_string("UTF8_STRING"), gotClipboard,
		                               GINT_TO_POINTER(g_readFromOther));
		return G_SOURCE_REMOVE;
	}, cb);
}

// ---------------------------------------------------------------- pasting
// inserts a rectangular block at the caret, line by line in the caret's column
void pasteColumn(const std::string& text)
{
	Sci_Position pos = (Sci_Position)sci(SCI_GETSELECTIONSTART);
	if (pos != (Sci_Position)sci(SCI_GETSELECTIONEND)) sci(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(""));
	Sci_Position line = (Sci_Position)sci(SCI_LINEFROMPOSITION, pos);
	Sci_Position col = (Sci_Position)sci(SCI_GETCOLUMN, pos);
	std::vector<std::string> rows = splitLines(text);
	std::string eol = docEol();
	Sci_Position endPos = pos;
	for (size_t i = 0; i < rows.size(); ++i) {
		Sci_Position l = line + (Sci_Position)i;
		if (l >= (Sci_Position)sci(SCI_GETLINECOUNT)) {
			sci(SCI_APPENDTEXT, eol.size(), reinterpret_cast<LPARAM>(eol.c_str()));
		}
		Sci_Position at = (Sci_Position)sci(SCI_FINDCOLUMN, l, col);
		Sci_Position have = (Sci_Position)sci(SCI_GETCOLUMN, at);
		std::string ins = have < col ? std::string((size_t)(col - have), ' ') + rows[i] : rows[i];
		sci(SCI_INSERTTEXT, at, reinterpret_cast<LPARAM>(ins.c_str()));
		endPos = at + (Sci_Position)ins.size();
	}
	sci(SCI_GOTOPOS, endPos);
}

void pasteItem(const Item& it)
{
	sci(SCI_BEGINUNDOACTION);
	if (it.rect) pasteColumn(it.text);
	else {
		std::string t = withEol(it.text, docEol());
		sci(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(t.c_str()));
	}
	sci(SCI_ENDUNDOACTION);
}

void pasteIndex(size_t i)
{
	if (i >= g_list.size()) return;
	Item it = g_list[i];
	pasteItem(it);
	toFront(i);
	setSystemClipboard(it);
}

void pasteAll()
{
	if (g_list.empty()) return;
	std::string eol = docEol();
	std::string all;
	size_t n = g_list.size();
	for (size_t k = 0; k < n; ++k) {
		const Item& it = g_list[g_set.pasteAllReverse ? n - 1 - k : k];
		if (k && g_set.pasteAllNewline) all += eol;
		all += withEol(it.text, eol);
	}
	sci(SCI_BEGINUNDOACTION);
	sci(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(all.c_str()));
	sci(SCI_ENDUNDOACTION);
}

// ---------------------------------------------------------------- paste menu
std::string menuText(const std::string& t, size_t index)
{
	std::string s;
	for (char c : t) {
		if (c == '\r') continue;
		s += (c == '\n' || c == '\t') ? ' ' : c;
	}
	// cut to the width (in characters), at a character boundary
	glong n = g_utf8_strlen(s.c_str(), -1);
	if (n > g_set.menuWidth) {
		const char* end = g_utf8_offset_to_pointer(s.c_str(), std::max(1, g_set.menuWidth - 3));
		s = std::string(s.c_str(), (size_t)(end - s.c_str())) + "...";
	}
	std::string label;
	for (char c : s) {
		if (c == '_') label += "__";   // a literal underscore in a mnemonic label
		else label += c;
	}
	if (!g_set.numbered) return label;
	char key = index < 9 ? (char)('1' + index) : index == 9 ? '0' : (char)('A' + index - 10);
	if (index > 35) return "   " + label;
	return std::string("_") + key + "  " + label;
}

void showPasteMenu(GdkEvent* mouseEvent)
{
	if (g_list.empty()) return;
	GtkWidget* m = gtk_menu_new();
	for (size_t i = 0; i < g_list.size(); ++i) {
		GtkWidget* it = gtk_menu_item_new_with_mnemonic(menuText(g_list[i].text, i).c_str());
		gtk_widget_set_tooltip_text(it, g_list[i].text.size() > 2000 ? (g_list[i].text.substr(0, 2000) + "...").c_str() : g_list[i].text.c_str());
		g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer p) { pasteIndex((size_t)GPOINTER_TO_INT(p)); }), GINT_TO_POINTER((int)i));
		gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
	}
	gtk_widget_show_all(m);
	g_signal_connect(m, "deactivate", G_CALLBACK(+[](GtkMenuShell* w, gpointer) {
		g_idle_add([](gpointer p) -> gboolean { gtk_widget_destroy(GTK_WIDGET(p)); return G_SOURCE_REMOVE; }, w);
	}), nullptr);
	gtk_menu_shell_select_first(GTK_MENU_SHELL(m), FALSE);
	GtkWidget* s = sciWidget();
	if (mouseEvent || !s || !gtk_widget_get_window(s)) {
		gtk_menu_popup_at_pointer(GTK_MENU(m), mouseEvent);
		return;
	}
	// below the caret
	Sci_Position pos = (Sci_Position)sci(SCI_GETCURRENTPOS);
	GdkRectangle r;
	r.x = (int)sci(SCI_POINTXFROMPOSITION, 0, pos);
	r.y = (int)sci(SCI_POINTYFROMPOSITION, 0, pos);
	r.width = 1;
	r.height = (int)sci(SCI_TEXTHEIGHT, sci(SCI_LINEFROMPOSITION, pos));
	gtk_menu_popup_at_rect(GTK_MENU(m), gtk_widget_get_window(s), &r, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, nullptr);
}

// ---------------------------------------------------------------- cyclic paste
struct Cyclic {
	bool active = false;
	size_t next = 0;
	Sci_Position selStart = -1, selEnd = -1;
} g_cyc;

void cyclicPaste()
{
	if (g_list.empty()) return;
	Sci_Position a = (Sci_Position)sci(SCI_GETSELECTIONSTART), b = (Sci_Position)sci(SCI_GETSELECTIONEND);
	if (!g_cyc.active) {
		g_cyc.active = true;
		sci(SCI_BEGINUNDOACTION);   // one undo step for the whole cycle
	}
	if (!(a == g_cyc.selStart && b == g_cyc.selEnd)) g_cyc.next = 0;
	if (g_cyc.next >= g_list.size()) g_cyc.next = 0;
	const Item& it = g_list[g_cyc.next];
	if (it.rect) {
		pasteColumn(it.text);
		b = (Sci_Position)sci(SCI_GETCURRENTPOS);
	} else {
		std::string t = withEol(it.text, docEol());
		sci(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(t.c_str()));
		b = a + (Sci_Position)t.size();
		sci(SCI_SETSEL, a, b);   // the pasted text stays selected for the next press
	}
	g_cyc.selStart = a;
	g_cyc.selEnd = b;
	++g_cyc.next;
}

void cyclicEnd()
{
	if (!g_cyc.active) return;
	g_cyc.active = false;
	sci(SCI_ENDUNDOACTION);
	size_t used = g_cyc.next == 0 ? g_list.size() - 1 : g_cyc.next - 1;
	sci(SCI_SETEMPTYSELECTION, sci(SCI_GETSELECTIONEND));
	g_cyc.next = 0;
	g_cyc.selStart = g_cyc.selEnd = -1;
	if (used < g_list.size()) {
		Item it = g_list[used];
		toFront(used);
		setSystemClipboard(it);
	}
}

// ---------------------------------------------------------------- auto copy of the selection
struct AutoCopy {
	guint timer = 0;
	Sci_Position prevStart = -1, prevEnd = -1;
	std::string prevText;
	std::string backup;        // the clipboard before the selection was auto-copied
	bool haveBackup = false;
} g_auto;

gboolean autoCopyTick(gpointer)
{
	if (!g_set.autoCopy) { g_auto.timer = 0; return G_SOURCE_REMOVE; }
	if (g_cyc.active) return G_SOURCE_CONTINUE;
	Sci_Position a = (Sci_Position)sci(SCI_GETSELECTIONSTART), b = (Sci_Position)sci(SCI_GETSELECTIONEND);
	if (a == g_auto.prevStart && b == g_auto.prevEnd) return G_SOURCE_CONTINUE;
	bool overlap = a != b && g_auto.prevStart != g_auto.prevEnd && a <= g_auto.prevEnd && b >= g_auto.prevStart;
	g_auto.prevStart = a;
	g_auto.prevEnd = b;
	if (a == b || sci(SCI_SELECTIONISRECTANGLE) || sci(SCI_GETSELECTIONS) > 1) return G_SOURCE_CONTINUE;
	std::string t((size_t)(b - a), '\0');
	Sci_TextRangeFull tr{{a, b}, &t[0]};
	sci(SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&tr));
	// a selection that grows or shrinks replaces its previous copy
	if (overlap && !g_list.empty() && g_list.front().text == g_auto.prevText) g_list.pop_front();
	if (!g_auto.haveBackup && !g_list.empty()) {
		g_auto.backup = g_list.front().text;
		g_auto.haveBackup = true;
	}
	g_auto.prevText = t;
	Item it{t, false};
	addItem(it);
	setSystemClipboard(it);
	return G_SOURCE_CONTINUE;
}

void restartAutoCopy()
{
	if (g_auto.timer) g_source_remove(g_auto.timer);
	g_auto.timer = 0;
	g_auto.prevStart = g_auto.prevEnd = -1;
	if (g_set.autoCopy) g_auto.timer = g_timeout_add(250, autoCopyTick, nullptr);
}

// ---------------------------------------------------------------- keys and mouse
gboolean onKeyPress(GtkWidget*, GdkEventKey* e, gpointer)
{
	GdkModifierType mods = (GdkModifierType)(e->state & gtk_accelerator_get_default_mod_mask());
	bool paste = ((mods == GDK_CONTROL_MASK) && (e->keyval == GDK_KEY_v || e->keyval == GDK_KEY_V)) ||
	             (mods == GDK_SHIFT_MASK && (e->keyval == GDK_KEY_Insert || e->keyval == GDK_KEY_KP_Insert));
	if (!paste) return FALSE;
	// text copied in another program enters the list when it is pasted here (option)
	if (g_havePendingOther) {
		g_havePendingOther = false;
		addItem(Item{g_pendingOther, false});
	}
	// with auto-copy, the selection being pasted over is on the clipboard: paste what was there before
	if (g_set.autoCopy && g_auto.haveBackup && sci(SCI_GETSELECTIONSTART) != sci(SCI_GETSELECTIONEND)) {
		for (size_t i = 0; i < g_list.size(); ++i)
			if (g_list[i].text == g_auto.backup) {
				Item it = g_list[i];
				toFront(i);
				setSystemClipboard(it);
				break;
			}
	}
	g_auto.haveBackup = false;
	return FALSE;
}

gboolean onKeyRelease(GtkWidget*, GdkEventKey* e, gpointer)
{
	if (g_cyc.active && (e->keyval == GDK_KEY_Control_L || e->keyval == GDK_KEY_Control_R)) cyclicEnd();
	return FALSE;
}

gboolean onSciButton(GtkWidget*, GdkEventButton* e, gpointer)
{
	if (!g_set.middleClick || e->type != GDK_BUTTON_PRESS || e->button != 2 || g_list.empty()) return FALSE;
	if (e->state & GDK_SHIFT_MASK) {
		showPasteMenu(reinterpret_cast<GdkEvent*>(e));
		return TRUE;
	}
	// the most recent item, where the mouse is
	Sci_Position pos = (Sci_Position)sci(SCI_POSITIONFROMPOINT, (WPARAM)e->x, (LPARAM)e->y);
	sci(SCI_GOTOPOS, pos);
	pasteIndex(0);
	return TRUE;
}

// connects the middle-click handler to the current tab's editor (each tab has its own)
void hookCurrentEditor()
{
	GtkWidget* s = sciWidget();
	if (!s || g_object_get_data(G_OBJECT(s), "multiclipboard-hooked")) return;
	g_object_set_data(G_OBJECT(s), "multiclipboard-hooked", GINT_TO_POINTER(1));
	g_signal_connect(s, "button-press-event", G_CALLBACK(onSciButton), nullptr);
}

// ---------------------------------------------------------------- settings
std::string settingsFile() { return configDir() + "/MultiClipboard.ini"; }
std::string sessionFile() { return configDir() + "/MultiClipboardList.ini"; }

void loadSettings()
{
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, settingsFile().c_str(), G_KEY_FILE_NONE, nullptr)) {
		auto i = [&](const char* g, const char* k, int& v) { GError* e = nullptr; int x = g_key_file_get_integer(kf, g, k, &e); if (!e) v = x; else g_error_free(e); };
		auto b = [&](const char* g, const char* k, bool& v) { GError* e = nullptr; gboolean x = g_key_file_get_boolean(kf, g, k, &e); if (!e) v = x; else g_error_free(e); };
		i("ClipboardList", "MaxClipboardItems", g_set.maxItems);
		b("ClipboardList", "SaveClipboardSession", g_set.saveSession);
		b("OSClipboard", "CopyFromOtherPrograms", g_set.copyFromOther);
		b("OSClipboard", "OnlyWhenPastedInNpp", g_set.onlyWhenPasted);
		b("OSClipboard", "IgnoreLargeText", g_set.ignoreLarge);
		i("OSClipboard", "IgnoreLargeTextSize", g_set.largeSize);
		b("PasteMenu", "UsePasteMenu", g_set.usePasteMenu);
		b("PasteMenu", "ShowNumberedPasteMenu", g_set.numbered);
		i("PasteMenu", "PasteMenuWidth", g_set.menuWidth);
		b("PasteMenu", "MiddleClickPaste", g_set.middleClick);
		b("AutoCopy", "AutoCopyTextSelection", g_set.autoCopy);
		b("MultiClipViewer", "NoEditLargeText", g_set.noEditLarge);
		i("MultiClipViewer", "NoEditLargeTextSize", g_set.noEditLargeSize);
		i("MultiClipViewer", "LargeTextDisplaySize", g_set.largeDisplay);
		b("MultiClipViewer", "PasteAllReverse", g_set.pasteAllReverse);
		b("MultiClipViewer", "PasteAllNewLine", g_set.pasteAllNewline);
	}
	g_key_file_free(kf);
	g_set.maxItems = std::clamp(g_set.maxItems, 1, 100);
	g_set.menuWidth = std::clamp(g_set.menuWidth, 10, 200);
}

void saveSettings()
{
	GKeyFile* kf = g_key_file_new();
	g_key_file_set_integer(kf, "ClipboardList", "MaxClipboardItems", g_set.maxItems);
	g_key_file_set_boolean(kf, "ClipboardList", "SaveClipboardSession", g_set.saveSession);
	g_key_file_set_boolean(kf, "OSClipboard", "CopyFromOtherPrograms", g_set.copyFromOther);
	g_key_file_set_boolean(kf, "OSClipboard", "OnlyWhenPastedInNpp", g_set.onlyWhenPasted);
	g_key_file_set_boolean(kf, "OSClipboard", "IgnoreLargeText", g_set.ignoreLarge);
	g_key_file_set_integer(kf, "OSClipboard", "IgnoreLargeTextSize", g_set.largeSize);
	g_key_file_set_boolean(kf, "PasteMenu", "UsePasteMenu", g_set.usePasteMenu);
	g_key_file_set_boolean(kf, "PasteMenu", "ShowNumberedPasteMenu", g_set.numbered);
	g_key_file_set_integer(kf, "PasteMenu", "PasteMenuWidth", g_set.menuWidth);
	g_key_file_set_boolean(kf, "PasteMenu", "MiddleClickPaste", g_set.middleClick);
	g_key_file_set_boolean(kf, "AutoCopy", "AutoCopyTextSelection", g_set.autoCopy);
	g_key_file_set_boolean(kf, "MultiClipViewer", "NoEditLargeText", g_set.noEditLarge);
	g_key_file_set_integer(kf, "MultiClipViewer", "NoEditLargeTextSize", g_set.noEditLargeSize);
	g_key_file_set_integer(kf, "MultiClipViewer", "LargeTextDisplaySize", g_set.largeDisplay);
	g_key_file_set_boolean(kf, "MultiClipViewer", "PasteAllReverse", g_set.pasteAllReverse);
	g_key_file_set_boolean(kf, "MultiClipViewer", "PasteAllNewLine", g_set.pasteAllNewline);
	g_key_file_save_to_file(kf, settingsFile().c_str(), nullptr);
	g_key_file_free(kf);
}

// the list, kept between sessions (option); the file is private as it may hold anything copied
void saveSession()
{
	std::string f = sessionFile();
	if (!g_set.saveSession) { g_unlink(f.c_str()); return; }
	GKeyFile* kf = g_key_file_new();
	g_key_file_set_integer(kf, "List", "count", (int)g_list.size());
	for (size_t i = 0; i < g_list.size(); ++i) {
		std::string g = "Item" + std::to_string(i);
		g_key_file_set_string(kf, g.c_str(), "text", g_list[i].text.c_str());
		g_key_file_set_boolean(kf, g.c_str(), "rect", g_list[i].rect);
	}
	gsize len = 0;
	gchar* data = g_key_file_to_data(kf, &len, nullptr);
	if (data && g_file_set_contents(f.c_str(), data, (gssize)len, nullptr)) g_chmod(f.c_str(), 0600);
	g_free(data);
	g_key_file_free(kf);
}

void loadSession()
{
	if (!g_set.saveSession) return;
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, sessionFile().c_str(), G_KEY_FILE_NONE, nullptr)) {
		int n = g_key_file_get_integer(kf, "List", "count", nullptr);
		for (int i = 0; i < n && (int)g_list.size() < g_set.maxItems; ++i) {
			std::string g = "Item" + std::to_string(i);
			gchar* t = g_key_file_get_string(kf, g.c_str(), "text", nullptr);
			if (t) g_list.push_back(Item{t, g_key_file_get_boolean(kf, g.c_str(), "rect", nullptr) != FALSE});
			g_free(t);
		}
	}
	g_key_file_free(kf);
}

// ---------------------------------------------------------------- MultiClip Viewer
struct Viewer {
	GtkWidget* panel = nullptr;
	GtkWidget* list = nullptr;
	GtkListStore* store = nullptr;
	GtkWidget* edit = nullptr;
	GtkWidget* note = nullptr;
	bool loading = false;
	int editing = -1;       // the item shown in the editor
	bool visible = false;
} g_view;

int selectedIndex()
{
	if (!g_view.list) return -1;
	GtkTreeModel* m;
	GtkTreeIter it;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(g_view.list)), &m, &it)) return -1;
	GtkTreePath* p = gtk_tree_model_get_path(m, &it);
	int i = gtk_tree_path_get_indices(p)[0];
	gtk_tree_path_free(p);
	return i;
}

void selectIndex(int i)
{
	if (!g_view.list || i < 0 || i >= (int)g_list.size()) return;
	GtkTreePath* p = gtk_tree_path_new_from_indices(i, -1);
	gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(g_view.list)), p);
	gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(g_view.list), p, nullptr, FALSE, 0, 0);
	gtk_tree_path_free(p);
}

std::string listLabel(const Item& it)
{
	std::string s;
	for (char c : it.text) {
		if (s.size() > 200) { s += "..."; break; }
		if (c == '\r') continue;
		s += c == '\n' ? std::string("\xE2\x86\xB5 ") : c == '\t' ? std::string(" ") : std::string(1, c);   // ↵ marks line ends
	}
	return it.rect ? "[column] " + s : s;
}

void showEditor(int i)
{
	if (!g_view.edit) return;
	g_view.loading = true;
	GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_view.edit));
	g_view.editing = i;
	if (i < 0 || i >= (int)g_list.size()) {
		gtk_text_buffer_set_text(b, "", -1);
		gtk_text_view_set_editable(GTK_TEXT_VIEW(g_view.edit), FALSE);
		gtk_widget_hide(g_view.note);
	} else {
		const std::string& t = g_list[(size_t)i].text;
		bool large = g_set.noEditLarge && (int)t.size() > g_set.noEditLargeSize;
		if (large) {
			const char* end = t.c_str() + std::min(t.size(), (size_t)g_set.largeDisplay);
			while (end > t.c_str() && (static_cast<unsigned char>(*end) & 0xC0) == 0x80) --end;   // a whole character
			std::string shown(t.c_str(), (size_t)(end - t.c_str()));
			gtk_text_buffer_set_text(b, shown.c_str(), -1);
			gtk_label_set_text(GTK_LABEL(g_view.note), ("*** Large text (" + std::to_string(t.size()) + " bytes): the start is shown, not editable ***").c_str());
			gtk_widget_show(g_view.note);
		} else {
			gtk_text_buffer_set_text(b, t.c_str(), -1);
			gtk_widget_hide(g_view.note);
		}
		gtk_text_view_set_editable(GTK_TEXT_VIEW(g_view.edit), !large);
	}
	g_view.loading = false;
}

void refreshViewer()
{
	if (!g_view.store) return;
	int sel = selectedIndex();
	g_view.loading = true;
	gtk_list_store_clear(g_view.store);
	for (size_t i = 0; i < g_list.size(); ++i) {
		GtkTreeIter it;
		gtk_list_store_append(g_view.store, &it);
		gtk_list_store_set(g_view.store, &it, 0, (int)i + 1, 1, listLabel(g_list[i]).c_str(), -1);
	}
	g_view.loading = false;
	if (!g_list.empty()) selectIndex(std::clamp(sel, 0, (int)g_list.size() - 1));
	else showEditor(-1);
}

void moveItem(int delta)
{
	int i = selectedIndex(), j = i + delta;
	if (i < 0 || j < 0 || j >= (int)g_list.size()) return;
	std::swap(g_list[(size_t)i], g_list[(size_t)j]);
	refreshViewer();
	selectIndex(j);
}

void deleteItem()
{
	int i = selectedIndex();
	if (i < 0) return;
	g_list.erase(g_list.begin() + i);
	refreshViewer();
}

void deleteAll()
{
	g_list.clear();
	refreshViewer();
}

void copyToSystem()
{
	int i = selectedIndex();
	if (i >= 0) setSystemClipboard(g_list[(size_t)i]);
}

void showOptions();

void viewerAction(int a)
{
	switch (a) {
	case 0: moveItem(-1); break;
	case 1: moveItem(1); break;
	case 2: { int i = selectedIndex(); if (i >= 0) pasteIndex((size_t)i); break; }
	case 3: pasteAll(); break;
	case 4: copyToSystem(); break;
	case 5: deleteItem(); break;
	case 6: deleteAll(); break;
	case 7: showOptions(); break;
	}
}

const struct { const char* icon; const char* tip; } kActions[] = {
	{"go-up", "Move Item Up"}, {"go-down", "Move Item Down"}, {"edit-paste", "Paste Item"},
	{"edit-select-all", "Paste All Items"}, {"edit-copy", "Copy To OS Clipboard"}, {"edit-delete", "Delete Item"},
	{"edit-clear-all", "Delete All Items"}, {"preferences-system", "MultiClipboard Options"},
};

void viewerMenu(GdkEvent* e)
{
	GtkWidget* m = gtk_menu_new();
	for (int a = 0; a < 8; ++a) {
		if (a == 2 || a == 5 || a == 7) gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
		GtkWidget* it = gtk_menu_item_new_with_label(kActions[a].tip);
		g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer p) { viewerAction(GPOINTER_TO_INT(p)); }), GINT_TO_POINTER(a));
		gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
	}
	gtk_widget_show_all(m);
	g_signal_connect(m, "deactivate", G_CALLBACK(+[](GtkMenuShell* w, gpointer) {
		g_idle_add([](gpointer p) -> gboolean { gtk_widget_destroy(GTK_WIDGET(p)); return G_SOURCE_REMOVE; }, w);
	}), nullptr);
	gtk_menu_popup_at_pointer(GTK_MENU(m), e);
}

void createViewer()
{
	if (g_view.panel) return;
	g_view.panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	GtkWidget* tb = gtk_toolbar_new();
	gtk_toolbar_set_style(GTK_TOOLBAR(tb), GTK_TOOLBAR_ICONS);
	gtk_toolbar_set_icon_size(GTK_TOOLBAR(tb), GTK_ICON_SIZE_SMALL_TOOLBAR);
	for (int a = 0; a < 8; ++a) {
		if (a == 2 || a == 5 || a == 7) gtk_toolbar_insert(GTK_TOOLBAR(tb), gtk_separator_tool_item_new(), -1);
		GtkToolItem* b = gtk_tool_button_new(gtk_image_new_from_icon_name(kActions[a].icon, GTK_ICON_SIZE_SMALL_TOOLBAR), kActions[a].tip);
		gtk_widget_set_tooltip_text(GTK_WIDGET(b), kActions[a].tip);
		g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkToolButton*, gpointer p) { viewerAction(GPOINTER_TO_INT(p)); }), GINT_TO_POINTER(a));
		gtk_toolbar_insert(GTK_TOOLBAR(tb), b, -1);
	}
	gtk_box_pack_start(GTK_BOX(g_view.panel), tb, FALSE, FALSE, 0);

	g_view.store = gtk_list_store_new(2, G_TYPE_INT, G_TYPE_STRING);
	g_view.list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(g_view.store));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(g_view.list), FALSE);
	GtkCellRenderer* rn = gtk_cell_renderer_text_new();
	g_object_set(rn, "foreground", "gray", nullptr);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g_view.list), gtk_tree_view_column_new_with_attributes("#", rn, "text", 0, nullptr));
	GtkCellRenderer* rt = gtk_cell_renderer_text_new();
	g_object_set(rt, "ellipsize", PANGO_ELLIPSIZE_END, "family", "Monospace", nullptr);
	GtkTreeViewColumn* tc = gtk_tree_view_column_new_with_attributes("Text", rt, "text", 1, nullptr);
	gtk_tree_view_column_set_expand(tc, TRUE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g_view.list), tc);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(g_view.list)), "changed", G_CALLBACK(+[](GtkTreeSelection*, gpointer) {
		if (!g_view.loading) showEditor(selectedIndex());
	}), nullptr);
	g_signal_connect(g_view.list, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath* p, GtkTreeViewColumn*, gpointer) {
		pasteIndex((size_t)gtk_tree_path_get_indices(p)[0]);
	}), nullptr);
	g_signal_connect(g_view.list, "button-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, gpointer) -> gboolean {
		if (e->type != GDK_BUTTON_PRESS || e->button != 3) return FALSE;
		GtkTreePath* p = nullptr;
		if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), (int)e->x, (int)e->y, &p, nullptr, nullptr, nullptr)) {
			gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(w)), p);
			gtk_tree_path_free(p);
		}
		viewerMenu(reinterpret_cast<GdkEvent*>(e));
		return TRUE;
	}), nullptr);
	// drag an item into a document to paste it there
	static GtkTargetEntry dragTargets[] = {{(gchar*)"UTF8_STRING", 0, 0}, {(gchar*)"text/plain;charset=utf-8", 0, 0}, {(gchar*)"text/plain", 0, 0}};
	gtk_drag_source_set(g_view.list, GDK_BUTTON1_MASK, dragTargets, G_N_ELEMENTS(dragTargets), GDK_ACTION_COPY);
	g_signal_connect(g_view.list, "drag-data-get", G_CALLBACK(+[](GtkWidget*, GdkDragContext*, GtkSelectionData* sel, guint, guint, gpointer) {
		int i = selectedIndex();
		if (i < 0) return;
		std::string t = withEol(g_list[(size_t)i].text, docEol());
		gtk_selection_data_set_text(sel, t.c_str(), (gint)t.size());
	}), nullptr);

	GtkWidget* sw1 = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw1), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_container_add(GTK_CONTAINER(sw1), g_view.list);

	GtkWidget* lower = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	g_view.note = gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(g_view.note), 0);
	gtk_label_set_line_wrap(GTK_LABEL(g_view.note), TRUE);
	gtk_widget_set_no_show_all(g_view.note, TRUE);
	gtk_box_pack_start(GTK_BOX(lower), g_view.note, FALSE, FALSE, 0);
	g_view.edit = gtk_text_view_new();
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(g_view.edit), TRUE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g_view.edit), GTK_WRAP_NONE);
	g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_view.edit)), "changed", G_CALLBACK(+[](GtkTextBuffer* b, gpointer) {
		// editing the selected item changes it in the list
		if (g_view.loading || g_view.editing < 0 || g_view.editing >= (int)g_list.size()) return;
		GtkTextIter s;
		GtkTextIter e;
		gtk_text_buffer_get_bounds(b, &s, &e);
		gchar* t = gtk_text_buffer_get_text(b, &s, &e, FALSE);
		g_list[(size_t)g_view.editing].text = t;
		g_free(t);
		GtkTreeIter it;
		if (gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(g_view.store), &it, nullptr, g_view.editing))
			gtk_list_store_set(g_view.store, &it, 1, listLabel(g_list[(size_t)g_view.editing]).c_str(), -1);
	}), nullptr);
	GtkWidget* sw2 = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw2), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_container_add(GTK_CONTAINER(sw2), g_view.edit);
	gtk_box_pack_start(GTK_BOX(lower), sw2, TRUE, TRUE, 0);

	GtkWidget* paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
	gtk_paned_pack1(GTK_PANED(paned), sw1, TRUE, FALSE);
	gtk_paned_pack2(GTK_PANED(paned), lower, TRUE, FALSE);
	gtk_paned_set_position(GTK_PANED(paned), 220);
	gtk_box_pack_start(GTK_BOX(g_view.panel), paned, TRUE, TRUE, 0);
	gtk_widget_show_all(g_view.panel);

	g_signal_connect(g_view.panel, "show", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g_view.visible = true;
		::SendMessage(g_npp._nppHandle, NPPM_SETMENUITEMCHECK, cmdId(CMD_VIEWER), TRUE);
	}), nullptr);
	g_signal_connect(g_view.panel, "hide", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g_view.visible = false;
		::SendMessage(g_npp._nppHandle, NPPM_SETMENUITEMCHECK, cmdId(CMD_VIEWER), FALSE);
	}), nullptr);

	g_object_ref_sink(g_view.panel);
	tTbData data{};
	data.hClient = g_view.panel;
	data.uMask = DWS_DF_CONT_RIGHT;
	data.pszModuleName = L"MultiClipboard.so";
	data.pszName = L"MultiClip Viewer";
	data.dlgID = CMD_VIEWER;
	::SendMessage(g_npp._nppHandle, NPPM_DMMREGASDCKDLG, 0, reinterpret_cast<LPARAM>(&data));
	refreshViewer();
}

void toggleViewer()
{
	if (!g_view.panel) {
		createViewer();
		::SendMessage(g_npp._nppHandle, NPPM_DMMSHOW, 0, reinterpret_cast<LPARAM>(g_view.panel));
		return;
	}
	::SendMessage(g_npp._nppHandle, g_view.visible ? NPPM_DMMHIDE : NPPM_DMMSHOW, 0, reinterpret_cast<LPARAM>(g_view.panel));
}

// ---------------------------------------------------------------- options dialog
void showOptions()
{
	GtkWidget* d = gtk_dialog_new_with_buttons("MultiClipboard Options", mainWindow(), GTK_DIALOG_MODAL,
		"_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, nullptr);
	gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
	gtk_window_set_resizable(GTK_WINDOW(d), FALSE);
	GtkWidget* g = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(g), 6);
	gtk_grid_set_column_spacing(GTK_GRID(g), 12);
	gtk_container_set_border_width(GTK_CONTAINER(g), 12);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), g, TRUE, TRUE, 0);
	int r = 0;
	auto heading = [&](const char* t) {
		GtkWidget* l = gtk_label_new(nullptr);
		gchar* m = g_markup_printf_escaped("<b>%s</b>", t);
		gtk_label_set_markup(GTK_LABEL(l), m);
		g_free(m);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		if (r) gtk_widget_set_margin_top(l, 6);
		gtk_grid_attach(GTK_GRID(g), l, 0, r++, 2, 1);
	};
	auto check = [&](const char* t, bool v, int indent = 12) {
		GtkWidget* c = gtk_check_button_new_with_label(t);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), v);
		gtk_widget_set_margin_start(c, indent);
		gtk_grid_attach(GTK_GRID(g), c, 0, r++, 2, 1);
		return c;
	};
	auto spin = [&](const char* t, int v, int lo, int hi) {
		GtkWidget* l = gtk_label_new(t);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_widget_set_margin_start(l, 12);
		gtk_grid_attach(GTK_GRID(g), l, 0, r, 1, 1);
		GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 1);
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
		gtk_grid_attach(GTK_GRID(g), s, 1, r++, 1, 1);
		return s;
	};
	heading("Clipboard list");
	GtkWidget* maxItems = spin("Number of clip texts to store", g_set.maxItems, 1, 100);
	GtkWidget* persist = check("Persist clipboard list across sessions", g_set.saveSession);
	heading("System clipboard");
	GtkWidget* other = check("Copy text from other programs", g_set.copyFromOther);
	GtkWidget* onlyPaste = check("But only when pasted into Notepad++", g_set.onlyWhenPasted, 36);
	GtkWidget* ignoreLarge = check("Do not copy large text", g_set.ignoreLarge);
	GtkWidget* largeSize = spin("Large text size (bytes)", g_set.largeSize, 100, 100000000);
	heading("Paste menu");
	GtkWidget* useMenu = check("Use paste menu (uncheck: use cyclic paste)", g_set.usePasteMenu);
	GtkWidget* numbered = check("Use numbered mnemonics in paste menu", g_set.numbered);
	GtkWidget* width = spin("Width of paste menu (characters)", g_set.menuWidth, 10, 200);
	GtkWidget* middle = check("Use middle click paste (Shift+middle click: paste menu)", g_set.middleClick);
	heading("Auto copy");
	GtkWidget* autoCopy = check("Auto copy text selection", g_set.autoCopy);
	heading("MultiClip Viewer");
	GtkWidget* noEdit = check("No editing of large text", g_set.noEditLarge);
	GtkWidget* noEditSize = spin("Large text size (bytes)", g_set.noEditLargeSize, 100, 100000000);
	GtkWidget* reverse = check("Paste All: items in reverse order", g_set.pasteAllReverse);
	GtkWidget* newline = check("Paste All: newline between items", g_set.pasteAllNewline);
	auto syncSensitive = +[](GtkToggleButton* t, gpointer w) { gtk_widget_set_sensitive(GTK_WIDGET(w), gtk_toggle_button_get_active(t)); };
	g_signal_connect(other, "toggled", G_CALLBACK(syncSensitive), onlyPaste);
	gtk_widget_set_sensitive(onlyPaste, g_set.copyFromOther);
	gtk_widget_show_all(d);
	gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(d), GTK_RESPONSE_OK));
	if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
		auto on = [](GtkWidget* w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)) != FALSE; };
		auto num = [](GtkWidget* w) { gtk_spin_button_update(GTK_SPIN_BUTTON(w)); return gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w)); };
		g_set.maxItems = num(maxItems);
		g_set.saveSession = on(persist);
		g_set.copyFromOther = on(other);
		g_set.onlyWhenPasted = on(onlyPaste);
		g_set.ignoreLarge = on(ignoreLarge);
		g_set.largeSize = num(largeSize);
		g_set.usePasteMenu = on(useMenu);
		g_set.numbered = on(numbered);
		g_set.menuWidth = num(width);
		g_set.middleClick = on(middle);
		g_set.autoCopy = on(autoCopy);
		g_set.noEditLarge = on(noEdit);
		g_set.noEditLargeSize = num(noEditSize);
		g_set.pasteAllReverse = on(reverse);
		g_set.pasteAllNewline = on(newline);
		while ((int)g_list.size() > g_set.maxItems) g_list.pop_back();
		saveSettings();
		saveSession();
		restartAutoCopy();
		refreshViewer();
		if (g_set.middleClick) hookCurrentEditor();
	}
	gtk_widget_destroy(d);
}

// ---------------------------------------------------------------- menu commands
void cmdViewer() { toggleViewer(); }
void cmdPaste()
{
	if (g_set.usePasteMenu) showPasteMenu(nullptr);
	else cyclicPaste();
}
void cmdOptions() { showOptions(); }
void cmdAbout()
{
	GtkWidget* d = gtk_message_dialog_new(mainWindow(), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK, "MultiClipboard " MULTICLIPBOARD_VERSION);
	gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d),
		"Keeps the most recently copied texts and pastes them back.\n\n"
		"MultiClip Viewer: the list, with an editor for the selected text. Double-click "
		"or drag an item into the document to paste it.\n"
		"MultiClipboard Paste (Ctrl+Shift+V): a menu of the list at the caret (keys 1-9, 0, A...), "
		"or with cyclic paste chosen in the options, each press replaces the pasted text with the "
		"next one; releasing Ctrl keeps it.\n"
		"Options: list size, text copied in other programs, auto copy of the selection, middle click "
		"paste, keeping the list between sessions.\n\n"
		"After MultiClipboard 2.1 for Notepad++ by LoonyChewy (GPL). Notepad++ for Linux version.");
	gtk_window_set_title(GTK_WINDOW(d), "About MultiClipboard");
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

void setItem(Cmd c, const wchar_t* name, PFUNCPLUGINCMD f, ShortcutKey* key = nullptr)
{
	wcsncpy(g_funcs[c]._itemName, name, sizeof(g_funcs[c]._itemName) / sizeof(wchar_t) - 1);
	g_funcs[c]._pFunc = f;
	g_funcs[c]._init2Check = false;
	g_funcs[c]._pShKey = key;
}

}  // namespace

extern "C" __declspec(dllexport) void setInfo(NppData d)
{
	g_npp = d;
	// upstream's Ctrl+Alt+V is ComparePlus's SVN Diff shortcut too: the viewer has none here
	setItem(CMD_VIEWER, L"&MultiClip Viewer...", cmdViewer);
	setItem(CMD_PASTE, L"MultiClipboard &Paste", cmdPaste, &g_keyPaste);
	setItem(CMD_OPTIONS, L"&Options...", cmdOptions);
	setItem(CMD_SEP, L"", nullptr);
	setItem(CMD_ABOUT, L"&About...", cmdAbout);
	loadSettings();
	loadSession();
}

extern "C" __declspec(dllexport) const TCHAR* getName() { return TEXT("MultiClipboard"); }
extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* n) { *n = CMD_COUNT; return g_funcs; }

extern "C" __declspec(dllexport) void beNotified(SCNotification* n)
{
	switch (n->nmhdr.code) {
	case NPPN_READY: {
		g_ready = true;
		g_signal_connect(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), "owner-change", G_CALLBACK(onOwnerChange), nullptr);
		if (GtkWindow* w = mainWindow()) {
			g_signal_connect(w, "key-press-event", G_CALLBACK(onKeyPress), nullptr);
			g_signal_connect(w, "key-release-event", G_CALLBACK(onKeyRelease), nullptr);
		}
		restartAutoCopy();
		hookCurrentEditor();
		break;
	}
	case NPPN_BUFFERACTIVATED:
		if (g_ready) hookCurrentEditor();
		if (g_cyc.active) cyclicEnd();
		break;
	case NPPN_SHUTDOWN:
		if (g_readTimer) g_source_remove(g_readTimer);
		g_readTimer = 0;
		saveSession();
		break;
	case SCN_MODIFIED:
		// remember deleted text (up to 1 MB): a cut puts it on the clipboard just after
		if ((n->modificationType & SC_MOD_DELETETEXT) && !(n->modificationType & (SC_PERFORMED_UNDO | SC_PERFORMED_REDO)) &&
		    n->text && n->length > 0 && n->length < (1 << 20))
			g_lastCut = comparable(std::string(n->text, (size_t)n->length));
		break;
	default:
		break;
	}
}

extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) { return TRUE; }
extern "C" __declspec(dllexport) BOOL isUnicode() { return TRUE; }
