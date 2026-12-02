// TextFX2 for Notepad++ for Linux: TextFX Tools > UUencode and Base64 Encode... (additions to the
// Linux build; upstream TextFX only has the decoders).
//
// UUencode produces exactly what `uuencode FILE NAME` (GNU sharutils) writes: a "begin MODE NAME"
// line, 45-byte lines prefixed with their length character, '`' for zero, then "`" and "end".
//
// Base64 Encode offers the options of base64encode.org (destination character set, newline
// separator, encode each line separately, split into 76-character lines, URL-safe) and matches the
// GNU coreutils command shown in the dialog: with the defaults (UTF-8, LF, 76-character lines) the
// result is byte for byte what `base64` prints, including its final newline; without line
// splitting it is `base64 -w 0` (no final newline); URL-safe is `basenc --base64url`.
//
// Both work on the selection, or on the whole document when nothing is selected, and can be undone
// in one step.
#include "linux_prelude.h"
#include "PluginInterface.h"
#include <gtk/gtk.h>
#include <sys/stat.h>
#include <string>
#include <vector>
#include <cstring>

extern NppData g_nppData;
extern "C" const char* tfxLinuxIniPath();

namespace {

std::string U8(const wchar_t* w)
{
	if (!w) return std::string();
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

HWND currentView()
{
	int which = 0;
	SendMessageW(g_nppData._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, (LPARAM)&which);
	return which == 0 ? g_nppData._scintillaMainHandle : g_nppData._scintillaSecondHandle;
}

// The text to encode: the selection, or the whole document when nothing is selected
struct Source {
	HWND view;
	Sci_Position start, end;
	std::string text;
};

bool getSource(Source& s)
{
	s.view = currentView();
	s.start = (Sci_Position)SendMessageW(s.view, SCI_GETSELECTIONSTART, 0, 0);
	s.end = (Sci_Position)SendMessageW(s.view, SCI_GETSELECTIONEND, 0, 0);
	if (SendMessageW(s.view, SCI_SELECTIONISRECTANGLE, 0, 0) || SendMessageW(s.view, SCI_GETSELECTIONS, 0, 0) > 1) {
		MessageBoxA(g_nppData._nppHandle, "This tool cannot process a rectangular or multiple selection", "TextFX2", MB_OK | MB_ICONSTOP);
		return false;
	}
	if (s.start == s.end) {
		s.start = 0;
		s.end = (Sci_Position)SendMessageW(s.view, SCI_GETLENGTH, 0, 0);
	}
	if (s.start == s.end) {
		MessageBoxA(g_nppData._nppHandle, "No text selected or document is empty", "TextFX2", MB_OK | MB_ICONSTOP);
		return false;
	}
	s.text.assign((size_t)(s.end - s.start), '\0');
	Sci_TextRangeFull tr;
	tr.chrg.cpMin = s.start;
	tr.chrg.cpMax = s.end;
	std::vector<char> buf((size_t)(s.end - s.start) + 1);
	tr.lpstrText = buf.data();
	SendMessageW(s.view, SCI_GETTEXTRANGEFULL, 0, (LPARAM)&tr);
	s.text.assign(buf.data(), (size_t)(s.end - s.start));   // may contain NUL bytes
	return true;
}

void replaceSource(const Source& s, const std::string& out)
{
	SendMessageW(s.view, SCI_BEGINUNDOACTION, 0, 0);
	SendMessageW(s.view, SCI_SETTARGETRANGE, s.start, s.end);
	SendMessageW(s.view, SCI_REPLACETARGET, out.size(), (LPARAM)out.data());
	SendMessageW(s.view, SCI_SETSEL, s.start, s.start + (Sci_Position)out.size());
	SendMessageW(s.view, SCI_ENDUNDOACTION, 0, 0);
}

// ---------------------------------------------------------------- uuencode
char uuChar(unsigned v) { v &= 0x3F; return v ? (char)(v + 32) : '`'; }

std::string uuencode(const std::string& data, unsigned mode, const std::string& name)
{
	char hdr[64];
	snprintf(hdr, sizeof(hdr), "begin %03o ", mode & 0777);
	std::string out = hdr + name + "\n";
	const unsigned char* p = reinterpret_cast<const unsigned char*>(data.data());
	size_t n = data.size();
	for (size_t off = 0; off < n; off += 45) {
		size_t len = std::min<size_t>(45, n - off);
		out += uuChar((unsigned)len);
		for (size_t i = 0; i < len; i += 3) {
			unsigned c1 = p[off + i];
			unsigned c2 = i + 1 < len ? p[off + i + 1] : 0;
			unsigned c3 = i + 2 < len ? p[off + i + 2] : 0;
			out += uuChar(c1 >> 2);
			out += uuChar(((c1 << 4) & 060) | ((c2 >> 4) & 017));
			out += uuChar(((c2 << 2) & 074) | ((c3 >> 6) & 03));
			out += uuChar(c3 & 077);
		}
		out += '\n';
	}
	out += "`\nend\n";
	return out;
}

// ---------------------------------------------------------------- base64
std::string base64(const std::string& data, bool urlSafe)
{
	static const char std64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	static const char url64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	const char* t = urlSafe ? url64 : std64;
	const unsigned char* p = reinterpret_cast<const unsigned char*>(data.data());
	size_t n = data.size();
	std::string out;
	out.reserve((n + 2) / 3 * 4);
	for (size_t i = 0; i < n; i += 3) {
		unsigned v = (unsigned)p[i] << 16 | (i + 1 < n ? (unsigned)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
		out += t[(v >> 18) & 63];
		out += t[(v >> 12) & 63];
		out += i + 1 < n ? t[(v >> 6) & 63] : '=';
		out += i + 2 < n ? t[v & 63] : '=';
	}
	return out;
}

struct B64Options {
	std::string charset = "UTF-8";
	bool crlf = false;          // newline separator
	bool eachLine = false;      // encode each line separately
	bool split76 = true;        // split into 76-character lines (as the base64 command does)
	bool urlSafe = false;
};

void loadOptions(B64Options& o)
{
	const char* ini = tfxLinuxIniPath();
	char cs[64] = "";
	GetPrivateProfileStringA("Base64", "Charset", "UTF-8", cs, sizeof(cs), ini);
	o.charset = cs[0] ? cs : "UTF-8";
	o.crlf = GetPrivateProfileIntA("Base64", "CRLF", 0, ini) != 0;
	o.eachLine = GetPrivateProfileIntA("Base64", "EachLine", 0, ini) != 0;
	o.split76 = GetPrivateProfileIntA("Base64", "Split76", 1, ini) != 0;
	o.urlSafe = GetPrivateProfileIntA("Base64", "UrlSafe", 0, ini) != 0;
	if (o.eachLine && o.split76) o.split76 = false;
}

void saveOptions(const B64Options& o)
{
	const char* ini = tfxLinuxIniPath();
	WritePrivateProfileStringA("Base64", "Charset", o.charset.c_str(), ini);
	WritePrivateProfileStringA("Base64", "CRLF", o.crlf ? "1" : "0", ini);
	WritePrivateProfileStringA("Base64", "EachLine", o.eachLine ? "1" : "0", ini);
	WritePrivateProfileStringA("Base64", "Split76", o.split76 ? "1" : "0", ini);
	WritePrivateProfileStringA("Base64", "UrlSafe", o.urlSafe ? "1" : "0", ini);
}

// Rewrites every line break (CRLF, CR or LF) as the chosen separator
std::string normaliseEol(const std::string& s, const char* sep)
{
	std::string r;
	r.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] == '\r') { r += sep; if (i + 1 < s.size() && s[i + 1] == '\n') ++i; }
		else if (s[i] == '\n') r += sep;
		else r += s[i];
	}
	return r;
}

// UTF-8 editor text -> bytes in the destination character set; false if a character can't be represented
bool toCharset(const std::string& in, const std::string& cs, std::string& out)
{
	if (g_ascii_strcasecmp(cs.c_str(), "UTF-8") == 0) { out = in; return true; }
	gsize written = 0;
	GError* err = nullptr;
	gchar* r = g_convert(in.data(), (gssize)in.size(), cs.c_str(), "UTF-8", nullptr, &written, &err);
	if (!r) { if (err) g_error_free(err); return false; }
	out.assign(r, written);
	g_free(r);
	return true;
}

// The equivalent GNU command line (for the dialog)
std::string commandFor(const B64Options& o)
{
	std::string conv;
	if (g_ascii_strcasecmp(o.charset.c_str(), "UTF-8") != 0) conv = "iconv -f UTF-8 -t " + o.charset + " | ";
	std::string enc = o.urlSafe ? "basenc --base64url" : "base64";
	if (o.eachLine) {
		std::string cmd = "while IFS= read -r l || [ -n \"$l\" ]; do printf %s \"$l\" | " + conv + enc + " -w 0; printf '" +
			(o.crlf ? "\\r\\n" : "\\n") + "'; done";
		return cmd;
	}
	std::string cmd = conv + enc + (o.split76 ? "" : " -w 0");
	if (o.crlf) cmd = "sed 's/$/\\r/' | " + cmd + (o.split76 ? " | sed 's/$/\\r/'" : "") + "   (for text ending with a line break)";
	return cmd;
}

bool encodeBase64(const std::string& text, const B64Options& o, std::string& out)
{
	const char* sep = o.crlf ? "\r\n" : "\n";
	out.clear();
	if (o.eachLine) {
		size_t pos = 0;
		while (pos < text.size()) {
			size_t e = text.find_first_of("\r\n", pos);
			std::string line = text.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
			std::string bytes;
			if (!toCharset(line, o.charset, bytes)) return false;
			out += base64(bytes, o.urlSafe);
			out += sep;
			if (e == std::string::npos) break;
			pos = e + ((text[e] == '\r' && e + 1 < text.size() && text[e + 1] == '\n') ? 2 : 1);
		}
		return true;
	}
	std::string bytes;
	if (!toCharset(normaliseEol(text, sep), o.charset, bytes)) return false;
	std::string b = base64(bytes, o.urlSafe);
	if (!o.split76) { out = b; return true; }
	for (size_t i = 0; i < b.size(); i += 76) {
		out += b.substr(i, 76);
		out += sep;
	}
	return true;
}

// base64encode.org's destination character sets; only those iconv supports here are offered
const char* const kCharsets[] = {
	"UTF-8", "ASCII", "ISO-8859-1", "ISO-8859-2", "ISO-8859-6", "ISO-8859-15", "Windows-1252", "ArmSCII-8", "BIG-5",
	"CP850", "CP866", "CP932", "CP936", "CP950", "CP50220", "CP50221", "CP50222", "CP51932", "EUC-CN", "EUC-JP",
	"EUC-KR", "EUC-TW", "GB18030", "HZ", "ISO-2022-JP", "ISO-2022-KR", "ISO-8859-3", "ISO-8859-4", "ISO-8859-5",
	"ISO-8859-7", "ISO-8859-8", "ISO-8859-9", "ISO-8859-10", "ISO-8859-13", "ISO-8859-14", "ISO-8859-16", "JIS",
	"KOI8-R", "KOI8-U", "SJIS", "UCS-2", "UCS-2BE", "UCS-2LE", "UCS-4", "UCS-4BE", "UCS-4LE", "UHC", "UTF-7",
	"UTF-16", "UTF-16BE", "UTF-16LE", "UTF-32", "UTF-32BE", "UTF-32LE", "UTF7-IMAP", "Windows-1251", "Windows-1254",
};

bool charsetAvailable(const char* cs)
{
	GIConv c = g_iconv_open(cs, "UTF-8");
	if (c == (GIConv)-1) return false;
	g_iconv_close(c);
	return true;
}

struct DlgUi {
	GtkWidget *charset, *lf, *crlf, *eachLine, *split, *url, *cmd;
	bool syncing = false;
};

void readUi(DlgUi* u, B64Options& o)
{
	gchar* cs = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(u->charset));
	o.charset = cs ? cs : "UTF-8";
	g_free(cs);
	o.crlf = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(u->crlf));
	o.eachLine = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(u->eachLine));
	o.split76 = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(u->split));
	o.urlSafe = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(u->url));
}

void refreshUi(DlgUi* u)
{
	if (u->syncing) return;
	B64Options o;
	readUi(u, o);
	// "Encode each line separately" and "Split lines into 76 character wide chunks" exclude each other
	gtk_widget_set_sensitive(u->split, !o.eachLine);
	gtk_widget_set_sensitive(u->eachLine, !o.split76);
	gtk_label_set_text(GTK_LABEL(u->cmd), commandFor(o).c_str());
}

GtkWidget* check(GtkWidget* box, const char* label, bool on)
{
	GtkWidget* c = gtk_check_button_new_with_mnemonic(label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), on);
	gtk_box_pack_start(GTK_BOX(box), c, FALSE, FALSE, 0);
	return c;
}

bool base64Dialog(B64Options& o)
{
	GtkWidget* dlg = gtk_dialog_new_with_buttons("TextFX - Base64 Encode", GTK_WINDOW(g_nppData._nppHandle), GTK_DIALOG_MODAL,
			"_Cancel", GTK_RESPONSE_CANCEL, "_Encode", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	gtk_window_set_resizable(GTK_WINDOW(dlg), FALSE);
	GtkWidget* c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
	gtk_container_set_border_width(GTK_CONTAINER(c), 12);
	gtk_box_set_spacing(GTK_BOX(c), 8);
	DlgUi u;

	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
	GtkWidget* l = gtk_label_new("Destination character set:");
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	gtk_grid_attach(GTK_GRID(grid), l, 0, 0, 1, 1);
	u.charset = gtk_combo_box_text_new();
	int idx = 0, sel = 0;
	for (const char* cs : kCharsets) {
		if (!charsetAvailable(cs)) continue;
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(u.charset), cs);
		if (g_ascii_strcasecmp(cs, o.charset.c_str()) == 0) sel = idx;
		++idx;
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(u.charset), sel);
	gtk_widget_set_tooltip_text(u.charset, "The text is converted from UTF-8 to this character set before it is encoded.");
	gtk_grid_attach(GTK_GRID(grid), u.charset, 1, 0, 1, 1);
	l = gtk_label_new("Destination newline separator:");
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	gtk_grid_attach(GTK_GRID(grid), l, 0, 1, 1, 1);
	GtkWidget* nl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
	u.lf = gtk_radio_button_new_with_label(nullptr, "LF (Unix)");
	u.crlf = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(u.lf), "CRLF (Windows)");
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(o.crlf ? u.crlf : u.lf), TRUE);
	gtk_box_pack_start(GTK_BOX(nl), u.lf, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(nl), u.crlf, FALSE, FALSE, 0);
	gtk_widget_set_tooltip_text(nl, "Line breaks in the text are rewritten to this style before encoding; it also separates the encoded lines.");
	gtk_grid_attach(GTK_GRID(grid), nl, 1, 1, 1, 1);
	gtk_box_pack_start(GTK_BOX(c), grid, FALSE, FALSE, 0);

	u.eachLine = check(c, "Encode each _line separately (useful for when you have multiple entries)", o.eachLine);
	u.split = check(c, "_Split lines into 76 character wide chunks (useful for MIME)", o.split76);
	u.url = check(c, "Perform _URL-safe encoding (uses Base64URL format)", o.urlSafe);

	GtkWidget* f = gtk_frame_new("Equivalent command");
	u.cmd = gtk_label_new("");
	gtk_label_set_selectable(GTK_LABEL(u.cmd), TRUE);
	gtk_label_set_line_wrap(GTK_LABEL(u.cmd), TRUE);
	gtk_label_set_max_width_chars(GTK_LABEL(u.cmd), 60);
	gtk_label_set_xalign(GTK_LABEL(u.cmd), 0);
	gtk_widget_set_margin_start(u.cmd, 8);
	gtk_widget_set_margin_end(u.cmd, 8);
	gtk_widget_set_margin_top(u.cmd, 6);
	gtk_widget_set_margin_bottom(u.cmd, 6);
	PangoAttrList* attrs = pango_attr_list_new();
	pango_attr_list_insert(attrs, pango_attr_family_new("monospace"));
	gtk_label_set_attributes(GTK_LABEL(u.cmd), attrs);
	pango_attr_list_unref(attrs);
	gtk_container_add(GTK_CONTAINER(f), u.cmd);
	gtk_box_pack_start(GTK_BOX(c), f, FALSE, FALSE, 0);
	GtkWidget* hint = gtk_label_new("Works on the selection, or on the whole document when nothing is selected.");
	gtk_label_set_xalign(GTK_LABEL(hint), 0);
	gtk_style_context_add_class(gtk_widget_get_style_context(hint), "dim-label");
	gtk_box_pack_start(GTK_BOX(c), hint, FALSE, FALSE, 0);

	for (GtkWidget* w : { u.lf, u.crlf, u.eachLine, u.split, u.url })
		g_signal_connect_swapped(w, "toggled", G_CALLBACK(refreshUi), &u);
	g_signal_connect_swapped(u.charset, "changed", G_CALLBACK(refreshUi), &u);
	refreshUi(&u);

	gtk_widget_show_all(dlg);
	gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK));   // Enter encodes
	bool ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK;
	if (ok) readUi(&u, o);
	gtk_widget_destroy(dlg);
	return ok;
}

}  // namespace

extern "C" void pfuuencode(void)
{
	Source s;
	if (!getSource(s)) return;
	// header: the document's file name and permissions, as `uuencode FILE NAME` writes them
	wchar_t name[MAX_PATH] = { 0 }, path[MAX_PATH] = { 0 };
	SendMessageW(g_nppData._nppHandle, NPPM_GETFILENAME, MAX_PATH, (LPARAM)name);
	SendMessageW(g_nppData._nppHandle, NPPM_GETFULLCURRENTPATH, MAX_PATH, (LPARAM)path);
	std::string n = U8(name), p = U8(path);
	if (n.empty()) n = "-";
	unsigned mode;
	struct stat st;
	if (!p.empty() && p[0] == '/' && stat(p.c_str(), &st) == 0) {
		mode = st.st_mode & 0777;
	}
	else {
		mode_t um = umask(0);
		umask(um);
		mode = 0666 & ~um;
	}
	replaceSource(s, uuencode(s.text, mode, n));
}

extern "C" void pfbase64encode(void)
{
	Source s;
	if (!getSource(s)) return;
	B64Options o;
	loadOptions(o);
	if (!base64Dialog(o)) return;
	saveOptions(o);
	std::string out;
	if (!encodeBase64(s.text, o, out)) {
		std::string msg = "The text contains characters that cannot be represented in " + o.charset + ".";
		MessageBoxA(g_nppData._nppHandle, msg.c_str(), "TextFX2", MB_OK | MB_ICONSTOP);
		return;
	}
	replaceSource(s, out);
}
