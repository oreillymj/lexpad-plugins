// XML Tools for Notepad++ for Linux: GTK versions of the plugin's MFC dialogs.
// Contents, messages and actions follow upstream's dialogs (by Nicolas Crittin, GPL-3.0-or-later):
// XPathEvalDlg, XSLTransformDlg, SelectFileDlg, MessageDlg, OptionsDlg, AboutBoxDlg, DebugDlg.
#include "StdAfx.h"
#include "XMLTools.h"
#include "Report.h"
#include "GtkDialogs.h"
#include "MessageDlg.h"
#include "SelectFileDlg.h"
#include "XPathEvalDlg.h"
#include "XSLTransformDlg.h"
#include "LibXml2Wrapper.h"
#include <gtk/gtk.h>
#include <libxml/xmlversion.h>
#include <libxslt/xsltconfig.h>

extern NppData nppData;

namespace {

const char* PAYPAL_URL = "https://www.paypal.com/cgi-bin/webscr?cmd=_donations&business=DG57JGRGA8KQY&lc=CH&item_name=XMLTools&currency_code=USD&bn=PP%2dDonationsBF%3abtn_donateCC_LG%2egif%3aNonHosted";

std::string u8(const std::wstring& w) { return Report::ucs2ToUtf8(w); }
std::wstring wide(const char* s) { return Report::utf8ToUcs2(s ? s : ""); }

GtkWindow* parentWindow() { return nppData._nppHandle ? GTK_WINDOW(nppData._nppHandle) : nullptr; }

HWND currentView()
{
	int which = 0;
	::SendMessage(nppData._nppHandle, NPPM_GETCURRENTSCINTILLA, 0, (LPARAM)&which);
	return which == 0 ? nppData._scintillaMainHandle : nppData._scintillaSecondHandle;
}

std::string currentText(HWND view)
{
	size_t len = (size_t)::SendMessage(view, SCI_GETLENGTH, 0, 0);
	std::string data(len + 1, '\0');
	::SendMessage(view, SCI_GETTEXT, len + 1, reinterpret_cast<LPARAM>(&data[0]));
	data.resize(len);
	return data;
}

GtkWidget* label(const char* text, float xalign = 0)
{
	GtkWidget* l = gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(l), xalign);
	return l;
}

// Windows-style "\r\n" text for GTK widgets
std::string lf(const std::wstring& w)
{
	std::string s = u8(w);
	std::string r;
	r.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i)
		if (!(s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n')) r += s[i];
	return r;
}

// File chooser; filters as {name, "*.a;*.b"} pairs
std::wstring chooseFile(GtkWindow* parent, const char* title, std::vector<std::pair<const char*, const char*>> filters)
{
	GtkWidget* dlg = gtk_file_chooser_dialog_new(title, parent, GTK_FILE_CHOOSER_ACTION_OPEN,
			"_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_local_only(GTK_FILE_CHOOSER(dlg), TRUE);
	wchar_t dir[MAX_PATH] = { 0 };
	::SendMessage(nppData._nppHandle, NPPM_GETCURRENTDIRECTORY, MAX_PATH, (LPARAM)dir);
	if (dir[0] == L'/') gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), u8(dir).c_str());
	for (auto& f : filters) {
		GtkFileFilter* ff = gtk_file_filter_new();
		gtk_file_filter_set_name(ff, f.first);
		gchar** pats = g_strsplit(f.second, ";", -1);
		for (gchar** p = pats; *p; ++p) gtk_file_filter_add_pattern(ff, *p);
		g_strfreev(pats);
		gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), ff);
	}
	std::wstring r;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
		gchar* fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
		r = wide(fn);
		g_free(fn);
	}
	gtk_widget_destroy(dlg);
	return r;
}

void setClipboardText(const std::string& s)
{
	GtkClipboard* cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
	gtk_clipboard_set_text(cb, s.c_str(), static_cast<gint>(s.size()));
	gtk_clipboard_store(cb);
}

GtkWidget* scrolledText(const std::string& text, bool monospace, int w, int h)
{
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
	gtk_widget_set_size_request(sw, w, h);
	GtkWidget* tv = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(tv), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(tv), monospace);
	gtk_text_view_set_left_margin(GTK_TEXT_VIEW(tv), 4);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv)), text.c_str(), -1);
	gtk_container_add(GTK_CONTAINER(sw), tv);
	gtk_widget_set_hexpand(sw, TRUE);
	gtk_widget_set_vexpand(sw, TRUE);
	return sw;
}

// ---------------------------------------------------------------- debug log
std::wstring g_debugLog;
GtkWidget* g_debugView = nullptr;
const size_t DEBUG_LOG_MAX = 200000;

}  // namespace

// Clipboard stand-in from StdAfx.h (Get current XPath copies the path)
HANDLE SetClipboardData(UINT format, HANDLE h)
{
	if (format == CF_UNICODETEXT && h) setClipboardText(u8(static_cast<const wchar_t*>(h)));
	free(h);
	return h;
}

// ================================================================ CMessageDlg
BOOL CMessageDlg::ShowWindow(int)
{
	GtkWidget* win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(win), "XML Tools plugin");
	gtk_window_set_transient_for(GTK_WINDOW(win), parentWindow());
	gtk_window_set_default_size(GTK_WINDOW(win), 640, 320);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	gtk_box_pack_start(GTK_BOX(box), scrolledText(lf(m_sMessage), true, 400, 160), TRUE, TRUE, 0);
	GtkWidget* ok = gtk_button_new_with_mnemonic("_OK");
	gtk_widget_set_halign(ok, GTK_ALIGN_END);
	gtk_box_pack_start(GTK_BOX(box), ok, FALSE, FALSE, 0);
	gtk_container_add(GTK_CONTAINER(win), box);
	g_signal_connect_swapped(ok, "clicked", G_CALLBACK(gtk_widget_destroy), win);
	g_signal_connect(win, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer p) { delete static_cast<CMessageDlg*>(p); }), this);
	gtk_widget_show_all(win);
	gtk_widget_grab_focus(ok);
	return TRUE;
}

INT_PTR CMessageDlg::DoModal()
{
	GtkWidget* dlg = gtk_dialog_new_with_buttons("XML Tools plugin", parentWindow(), GTK_DIALOG_MODAL,
			"_OK", GTK_RESPONSE_OK, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dlg), 640, 320);
	GtkWidget* c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
	gtk_container_set_border_width(GTK_CONTAINER(c), 8);
	gtk_box_pack_start(GTK_BOX(c), scrolledText(lf(m_sMessage), true, 400, 160), TRUE, TRUE, 0);
	gtk_widget_show_all(dlg);
	gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);
	return IDOK;
}

// ================================================================ CSelectFileDlg
namespace {
struct SelectUi {
	CSelectFileDlg* d;
	GtkWidget *dlg, *file, *ns, *sample;
};

void setSample(SelectUi* ui)
{
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(ui->sample)), lf(ui->d->m_sRootElemenSample).c_str(), -1);
}

void browseSchema(SelectUi* ui)
{
	std::wstring ret = chooseFile(GTK_WINDOW(ui->dlg), "Select XML schema",
			{ { "XML Schema (*.xsd)", "*.xsd" }, { "All files (*.*)", "*" } });
	if (ret.empty()) return;
	CSelectFileDlg* d = ui->d;
	if (d->m_sRootElementName.GetLength() > 0) {
		// look for a targetNamespace on the schema's root element
		gchar* contents = nullptr;
		gsize len = 0;
		std::wstring targetNamespace;
		bool found = false;
		if (g_file_get_contents(u8(ret).c_str(), &contents, &len, nullptr)) {
			LibXml2Wrapper wrapper(contents, len);
			std::vector<XPathResultEntryType> nodes = wrapper.xpathEvaluate(L"/xs:schema/@targetNamespace", L"xmlns:xs=\"http://www.w3.org/2001/XMLSchema\"");
			if (nodes.size() == 1) { targetNamespace = nodes.at(0).value; found = true; }
			g_free(contents);
		}
		d->m_sRootElemenSample = L"<";
		d->m_sRootElemenSample += d->m_sRootElementName;
		d->m_sRootElemenSample += L"\r\n    xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"";
		if (found) {
			gtk_entry_set_text(GTK_ENTRY(ui->ns), u8(targetNamespace).c_str());
			d->m_sRootElemenSample += L"\r\n    xsi:schemaLocation=\"";
			d->m_sRootElemenSample += targetNamespace;
			d->m_sRootElemenSample += L" ";
		}
		else {
			gtk_entry_set_text(GTK_ENTRY(ui->ns), "");
			d->m_sRootElemenSample += L"\r\n    xsi:noNamespaceSchemaLocation=\"";
		}
		d->m_sRootElemenSample += ret;
		d->m_sRootElemenSample += L"\">";
		setSample(ui);
	}
	gtk_entry_set_text(GTK_ENTRY(ui->file), u8(ret).c_str());
}
}

INT_PTR CSelectFileDlg::DoModal()
{
	SelectUi ui { this };
	ui.dlg = gtk_dialog_new_with_buttons("XML Tools - Select XML schema", parentWindow(), GTK_DIALOG_MODAL,
			"_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(ui.dlg), GTK_RESPONSE_OK);
	gtk_window_set_default_size(GTK_WINDOW(ui.dlg), 620, -1);
	GtkWidget* c = gtk_dialog_get_content_area(GTK_DIALOG(ui.dlg));
	gtk_container_set_border_width(GTK_CONTAINER(c), 10);
	gtk_box_set_spacing(GTK_BOX(c), 6);
	gtk_box_pack_start(GTK_BOX(c), label("The document does not declare its schema. Please select the XML schema (XSD) to validate it with:"), FALSE, FALSE, 0);

	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	gtk_grid_attach(GTK_GRID(grid), label("XML schema file:"), 0, 0, 1, 1);
	ui.file = gtk_entry_new();
	gtk_widget_set_hexpand(ui.file, TRUE);
	gtk_entry_set_activates_default(GTK_ENTRY(ui.file), TRUE);
	gtk_entry_set_text(GTK_ENTRY(ui.file), u8(m_sSelectedFilename).c_str());
	gtk_grid_attach(GTK_GRID(grid), ui.file, 1, 0, 1, 1);
	GtkWidget* browse = gtk_button_new_with_mnemonic("_Browse...");
	gtk_grid_attach(GTK_GRID(grid), browse, 2, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), label("Validation namespace:"), 0, 1, 1, 1);
	ui.ns = gtk_entry_new();
	gtk_entry_set_activates_default(GTK_ENTRY(ui.ns), TRUE);
	gtk_entry_set_text(GTK_ENTRY(ui.ns), u8(m_sValidationNamespace).c_str());
	gtk_grid_attach(GTK_GRID(grid), ui.ns, 1, 1, 2, 1);
	gtk_box_pack_start(GTK_BOX(c), grid, FALSE, FALSE, 0);

	gtk_box_pack_start(GTK_BOX(c), label("To avoid this prompt, declare the schema in the root element, for instance:"), FALSE, FALSE, 0);
	GtkWidget* sw = scrolledText("", true, 400, 90);
	ui.sample = gtk_bin_get_child(GTK_BIN(sw));
	gtk_box_pack_start(GTK_BOX(c), sw, TRUE, TRUE, 0);
	setSample(&ui);

	g_signal_connect_swapped(browse, "clicked", G_CALLBACK(+[](SelectUi* u) { browseSchema(u); }), &ui);
	gtk_widget_show_all(ui.dlg);

	INT_PTR result = IDCANCEL;
	if (gtk_dialog_run(GTK_DIALOG(ui.dlg)) == GTK_RESPONSE_OK) {
		m_sSelectedFilename = wide(gtk_entry_get_text(GTK_ENTRY(ui.file)));
		m_sValidationNamespace = wide(gtk_entry_get_text(GTK_ENTRY(ui.ns)));
		result = m_sSelectedFilename.IsEmpty() ? IDCANCEL : IDOK;
	}
	gtk_widget_destroy(ui.dlg);
	return result;
}

// ================================================================ CXPathEvalDlg
void CXPathEvalDlg::build()
{
	m_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(m_window), "XML Tools - XPath expression evaluation");
	gtk_window_set_transient_for(GTK_WINDOW(m_window), parentWindow());
	gtk_window_set_default_size(GTK_WINDOW(m_window), 720, 420);
	g_signal_connect(m_window, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), nullptr);

	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 8);
	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	gtk_grid_attach(GTK_GRID(grid), label("XPath expression:"), 0, 0, 1, 1);
	m_expr = gtk_entry_new();
	gtk_widget_set_hexpand(m_expr, TRUE);
	gtk_grid_attach(GTK_GRID(grid), m_expr, 1, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), label("Namespace definition:"), 0, 1, 1, 1);
	m_ns = gtk_entry_new();
	gtk_grid_attach(GTK_GRID(grid), m_ns, 1, 1, 1, 1);
	GtkWidget* info = label("If your expression requires namespaces, please declare them in \"Namespace definition\" field "
			"the same way you declare namespaces in xml, for instance:\n"
			"xmlns:npp='http://notepad-plus-plus.org' xmlns:a='another-namespace'");
	gtk_label_set_line_wrap(GTK_LABEL(info), TRUE);
	gtk_label_set_selectable(GTK_LABEL(info), TRUE);
	gtk_grid_attach(GTK_GRID(grid), info, 1, 2, 1, 1);
	gtk_box_pack_start(GTK_BOX(box), grid, FALSE, FALSE, 0);

	GtkWidget* buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_widget_set_halign(buttons, GTK_ALIGN_END);
	GtkWidget* eval = gtk_button_new_with_mnemonic("_Evaluate");
	GtkWidget* copy = gtk_button_new_with_mnemonic("_Copy to clipboard");
	GtkWidget* clear = gtk_button_new_with_mnemonic("C_lear list");
	gtk_box_pack_start(GTK_BOX(buttons), eval, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(buttons), copy, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(buttons), clear, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), buttons, FALSE, FALSE, 0);

	m_store = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
	GtkWidget* tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(m_store));
	const char* titles[] = { "Type", "Name", "Value" };
	const int widths[] = { 110, 160, 380 };
	for (int i = 0; i < 3; ++i) {
		GtkCellRenderer* r = gtk_cell_renderer_text_new();
		GtkTreeViewColumn* col = gtk_tree_view_column_new_with_attributes(titles[i], r, "text", i, NULL);
		gtk_tree_view_column_set_resizable(col, TRUE);
		gtk_tree_view_column_set_fixed_width(col, widths[i]);
		gtk_tree_view_column_set_sizing(col, GTK_TREE_VIEW_COLUMN_FIXED);
		gtk_tree_view_append_column(GTK_TREE_VIEW(tree), col);
	}
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
	gtk_container_add(GTK_CONTAINER(sw), tree);
	gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 0);
	gtk_container_add(GTK_CONTAINER(m_window), box);

	g_signal_connect_swapped(eval, "clicked", G_CALLBACK(+[](CXPathEvalDlg* d) { d->evaluate(); }), this);
	g_signal_connect_swapped(m_expr, "activate", G_CALLBACK(+[](CXPathEvalDlg* d) { d->evaluate(); }), this);
	g_signal_connect_swapped(m_ns, "activate", G_CALLBACK(+[](CXPathEvalDlg* d) { d->evaluate(); }), this);
	g_signal_connect_swapped(copy, "clicked", G_CALLBACK(+[](CXPathEvalDlg* d) { d->copyToClipboard(); }), this);
	g_signal_connect_swapped(clear, "clicked", G_CALLBACK(+[](CXPathEvalDlg* d) { d->clearList(); }), this);
	g_signal_connect(m_window, "key-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventKey* e, gpointer) -> gboolean {
		if (e->keyval == GDK_KEY_Escape) { gtk_widget_hide(w); return TRUE; }
		return FALSE;
	}), nullptr);
}

INT_PTR CXPathEvalDlg::DoModal()
{
	if (!m_window) build();
	gtk_widget_show_all(m_window);
	gtk_window_present(GTK_WINDOW(m_window));
	gtk_widget_grab_focus(m_expr);
	return IDOK;
}

void CXPathEvalDlg::addRow(const std::wstring& type, const std::wstring& name, const std::wstring& value)
{
	GtkTreeIter it;
	gtk_list_store_append(m_store, &it);
	gtk_list_store_set(m_store, &it, 0, u8(type).c_str(), 1, u8(name).c_str(), 2, u8(value).c_str(), -1);
	m_sResult += type + L"\t" + name + L"\t" + value + L"\n";
}

void CXPathEvalDlg::evaluate()
{
	m_sResult.clear();
	std::wstring expr = wide(gtk_entry_get_text(GTK_ENTRY(m_expr)));
	if (expr.empty()) {
		Report::_printf_err(L"Empty expression; evaluation aborted.");
		return;
	}
	HWND view = currentView();
	std::string data = currentText(view);
	LibXml2Wrapper wrapper(data.c_str(), data.size());
	std::vector<XPathResultEntryType> nodes = wrapper.xpathEvaluate(expr, wide(gtk_entry_get_text(GTK_ENTRY(m_ns))));
	std::vector<ErrorEntryType> errors = wrapper.getLastErrors();
	if (errors.empty()) {
		gtk_list_store_clear(m_store);
		if (nodes.empty()) addRow(L"", L"No result", L"");
		else for (auto& n : nodes) addRow(n.type, n.name, n.value);
	}
	else {
		displayXMLErrors(errors, view, L"Error: unable to parse XML", ERRORS_DISPLAY_MODE_ALERT);
	}
}

void CXPathEvalDlg::copyToClipboard()
{
	if (m_sResult.empty()) {
		Report::_printf_inf(L"Result is empty.");
	}
	else {
		setClipboardText(u8(m_sResult));
		Report::_printf_inf(L"Result has been copied into clipboard.");
	}
}

void CXPathEvalDlg::clearList()
{
	gtk_list_store_clear(m_store);
	m_sResult.clear();
}

// ================================================================ CXSLTransformDlg
void CXSLTransformDlg::build()
{
	m_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(m_window), "XML Tools - XSL Transformation");
	gtk_window_set_transient_for(GTK_WINDOW(m_window), parentWindow());
	gtk_window_set_default_size(GTK_WINDOW(m_window), 600, -1);
	g_signal_connect(m_window, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), nullptr);

	GtkWidget* grid = gtk_grid_new();
	gtk_container_set_border_width(GTK_CONTAINER(grid), 10);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	GtkWidget* help = label("Transforms the current document with the selected XSL stylesheet (or, when the current document "
			"is a stylesheet, transforms the selected XML file with it). The result opens in a new document.");
	gtk_label_set_line_wrap(GTK_LABEL(help), TRUE);
	gtk_grid_attach(GTK_GRID(grid), help, 0, 0, 3, 1);
	gtk_grid_attach(GTK_GRID(grid), label("XSL / XML file:"), 0, 1, 1, 1);
	m_file = gtk_entry_new();
	gtk_widget_set_hexpand(m_file, TRUE);
	gtk_grid_attach(GTK_GRID(grid), m_file, 1, 1, 1, 1);
	GtkWidget* browse = gtk_button_new_with_mnemonic("_Browse...");
	gtk_grid_attach(GTK_GRID(grid), browse, 2, 1, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), label("Transformation options:"), 0, 2, 1, 1);
	m_options = gtk_entry_new();
	gtk_grid_attach(GTK_GRID(grid), m_options, 1, 2, 2, 1);
	GtkWidget* hint = label("Stylesheet parameters, for instance:  param1=value1 param2='value 2'");
	gtk_style_context_add_class(gtk_widget_get_style_context(hint), "dim-label");
	gtk_grid_attach(GTK_GRID(grid), hint, 1, 3, 2, 1);
	GtkWidget* transformBtn = gtk_button_new_with_mnemonic("_Transform");
	gtk_widget_set_halign(transformBtn, GTK_ALIGN_END);
	gtk_grid_attach(GTK_GRID(grid), transformBtn, 0, 4, 3, 1);
	gtk_container_add(GTK_CONTAINER(m_window), grid);

	g_signal_connect_swapped(browse, "clicked", G_CALLBACK(+[](CXSLTransformDlg* d) { d->browse(); }), this);
	g_signal_connect_swapped(transformBtn, "clicked", G_CALLBACK(+[](CXSLTransformDlg* d) { d->transform(); }), this);
	g_signal_connect_swapped(m_file, "activate", G_CALLBACK(+[](CXSLTransformDlg* d) { d->transform(); }), this);
	g_signal_connect_swapped(m_options, "activate", G_CALLBACK(+[](CXSLTransformDlg* d) { d->transform(); }), this);
	g_signal_connect(m_window, "key-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventKey* e, gpointer) -> gboolean {
		if (e->keyval == GDK_KEY_Escape) { gtk_widget_hide(w); return TRUE; }
		return FALSE;
	}), nullptr);
}

BOOL CXSLTransformDlg::ShowWindow(int)
{
	if (!m_window) build();
	gtk_widget_show_all(m_window);
	gtk_window_present(GTK_WINDOW(m_window));
	return TRUE;
}

void CXSLTransformDlg::browse()
{
	std::wstring ret = chooseFile(GTK_WINDOW(m_window), "Select XSL or XML file",
			{ { "XML/XSL Files", "*.xml;*.xsl;*.xslt" }, { "All files", "*" } });
	if (!ret.empty()) gtk_entry_set_text(GTK_ENTRY(m_file), u8(ret).c_str());
}

void CXSLTransformDlg::transform()
{
	std::wstring file = wide(gtk_entry_get_text(GTK_ENTRY(m_file)));
	if (file.empty()) {
		Report::_printf_err(L"Cannot continue, missing parameters. Please select a file.");
		return;
	}
	HWND view = currentView();
	std::string data = currentText(view);
	LibXml2Wrapper wrapper(data.c_str(), data.size());
	XSLTransformResultType res;
	if (wrapper.xslTransform(file, &res, wide(gtk_entry_get_text(GTK_ENTRY(m_options))))) {
		::SendMessage(nppData._nppHandle, NPPM_MENUCOMMAND, 0, IDM_FILE_NEW);
		if (res.encoding != UniMode::uniEnd) Report::setEncoding(res.encoding, nppData._nppHandle);
		HWND newView = currentView();
		::SendMessage(newView, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(res.data.c_str()));
	}
	else {
		displayXMLErrors(wrapper.getLastErrors(), view, L"Error while XSL transformation");
	}
}

// ================================================================ Options
namespace {
struct OptionsUi {
	GtkWidget *dbgLevel, *errMode, *annotStyle, *annotHlStyle, *maxErrors, *xpathIndex;
	GtkWidget *xpathStatus, *identity, *dumpAttr;
	GtkWidget *amp, *lt, *gt, *quote, *apos;
	GtkWidget *engine, *autoclose, *conformity, *maxIndent, *spacePreserve;
};

GtkWidget* addRow(GtkWidget* grid, int& row, const char* text, GtkWidget* w, const char* tip)
{
	GtkWidget* l = label(text);
	gtk_widget_set_tooltip_text(l, tip);
	gtk_widget_set_tooltip_text(w, tip);
	gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), w, 1, row, 1, 1);
	++row;
	return w;
}

GtkWidget* spin(int lo, int hi, int v)
{
	GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
	gtk_widget_set_halign(s, GTK_ALIGN_START);
	return s;
}

GtkWidget* check(bool v)
{
	GtkWidget* c = gtk_check_button_new();
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), v);
	return c;
}

GtkWidget* combo(std::initializer_list<const char*> items, const std::wstring& current)
{
	GtkWidget* c = gtk_combo_box_text_new();
	int i = 0, sel = 0;
	for (const char* it : items) {
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(c), it, it);
		if (u8(current) == it) sel = i;
		++i;
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(c), sel);
	gtk_widget_set_halign(c, GTK_ALIGN_START);
	return c;
}

GtkWidget* section(GtkWidget* box, const char* title)
{
	GtkWidget* f = gtk_frame_new(title);
	GtkWidget* grid = gtk_grid_new();
	gtk_container_set_border_width(GTK_CONTAINER(grid), 8);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
	gtk_container_add(GTK_CONTAINER(f), grid);
	gtk_box_pack_start(GTK_BOX(box), f, FALSE, FALSE, 0);
	return grid;
}

bool on(GtkWidget* w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)); }
int num(GtkWidget* w) { return gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w)); }
std::wstring sel(GtkWidget* w)
{
	const gchar* id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(w));
	return wide(id ? id : "");
}

// Shows sample annotations in the current view with both configured styles
void viewAnnotationStyles(OptionsUi* ui)
{
	HWND view = currentView();
	const int st = num(ui->annotStyle), hl = num(ui->annotHlStyle);
	clearErrors(view, true);
	std::string text = "This is an annotation with style " + std::to_string(st) + "\nThis is a highlighted annotation with style " + std::to_string(hl);
	size_t line = (size_t)::SendMessage(view, SCI_LINEFROMPOSITION, ::SendMessage(view, SCI_GETCURRENTPOS, 0, 0), 0);
	std::string styles(text.size(), static_cast<char>(st));
	size_t nl = text.find('\n');
	for (size_t i = nl + 1; i < text.size(); ++i) styles[i] = static_cast<char>(hl);
	::SendMessage(view, SCI_ANNOTATIONSETTEXT, line, reinterpret_cast<LPARAM>(text.c_str()));
	::SendMessage(view, SCI_ANNOTATIONSETSTYLES, line, reinterpret_cast<LPARAM>(styles.data()));
	::SendMessage(view, SCI_ANNOTATIONSETVISIBLE, 1, 0);
}
}

bool gtkdlg::showOptions()
{
	OptionsUi ui {};
	GtkWidget* dlg = gtk_dialog_new_with_buttons("XML Tools - Options", parentWindow(), GTK_DIALOG_MODAL,
			"_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
	gtk_container_set_border_width(GTK_CONTAINER(c), 10);
	GtkWidget* cols = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
	GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
	GtkWidget* right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
	gtk_box_pack_start(GTK_BOX(cols), left, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(cols), right, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(c), cols, TRUE, TRUE, 0);

	int row = 0;
	GtkWidget* g = section(left, "Options");
	ui.dbgLevel = addRow(g, row, "Debug level", spin(0, 3, static_cast<int>(config.dbgLevel)), "0 = TRACE, 1 = INFO, 2 = WARNINGS, 3 = ERRORS");
	ui.errMode = addRow(g, row, "Error display mode", combo({ "Annotation", "Dialog", "Alert" }, xmltoolsoptions.errorDisplayMode),
			"How errors are reported:\n- Annotation: below the line in error in the editor\n- Dialog: in a list window\n- Alert: one message box per error");
	ui.annotStyle = addRow(g, row, "Annotations style", spin(0, 255, xmltoolsoptions.annotationStyle),
			"Error messages style when displayed as annotations. Use \"View annotation styles\" to preview them.");
	ui.annotHlStyle = addRow(g, row, "Highlighted annotations style", spin(0, 255, xmltoolsoptions.annotationHighlightStyle),
			"Style of the current error's annotation when navigating between errors.");
	GtkWidget* viewStyles = gtk_button_new_with_mnemonic("_View annotation styles");
	gtk_widget_set_halign(viewStyles, GTK_ALIGN_START);
	gtk_grid_attach(GTK_GRID(g), viewStyles, 1, row++, 1, 1);
	ui.maxErrors = addRow(g, row, "Max displayed errors", spin(-1, 100000, xmltoolsoptions.maxErrorsNum),
			"Maximum number of displayed errors. -1 means no limit.");
	ui.xpathIndex = addRow(g, row, "Add node position in XPath", check(xmltoolsoptions.printXPathIndex),
			"Additionally shows the nodes position in XPath, e.g. /a/b[2]/c[1]");

	row = 0;
	g = section(left, "Status bar");
	ui.xpathStatus = addRow(g, row, "Display current XPath in statusbar", check(xmltoolsoptions.xpathOnStatusbar),
			"When enabled, the current XPath is shown in the status bar of XML documents.");
	ui.identity = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(ui.identity), u8(xmltoolsoptions.identityAttributes).c_str());
	addRow(g, row, "Identity attribute names", ui.identity,
			"Semicolon-separated list of attribute names that identify nodes (shown in the XPath predicates), e.g. id;name");
	ui.dumpAttr = addRow(g, row, "Dump attributes name", check(xmltoolsoptions.dumpAttributeName),
			"Show the identity attributes with their names, e.g. [@id='x'] instead of ['x']");

	row = 0;
	g = section(right, "XML to Text conversion");
	ui.amp = addRow(g, row, "& / &amp;", check(xmltoolsoptions.convertAmp), "Convert & into &amp; (and back) when escaping/unescaping.");
	ui.lt = addRow(g, row, "< / &lt;", check(xmltoolsoptions.convertLt), "Convert < into &lt; (and back) when escaping/unescaping.");
	ui.gt = addRow(g, row, "> / &gt;", check(xmltoolsoptions.convertGt), "Convert > into &gt; (and back) when escaping/unescaping.");
	ui.quote = addRow(g, row, "\" / &quot;", check(xmltoolsoptions.convertQuote), "Convert \" into &quot; (and back) when escaping/unescaping.");
	ui.apos = addRow(g, row, "' / &apos;", check(xmltoolsoptions.convertApos), "Convert ' into &apos; (and back) when escaping/unescaping.");

	row = 0;
	g = section(right, "Pretty print options");
	ui.engine = addRow(g, row, "Formatting engine", combo({ "SimpleXml", "QuickXml", "StringXml" }, xmltoolsoptions.formatingEngine),
			"The pretty print and linearize engine. QuickXml is the fastest and recommended one.");
	ui.autoclose = addRow(g, row, "Auto-close tags", check(xmltoolsoptions.ppAutoclose),
			"Turn empty elements into self-closing tags on pretty print, e.g. <a></a> becomes <a/>");
	ui.conformity = addRow(g, row, "Ensure conformity", check(xmltoolsoptions.ensureConformity),
			"Keep the XML content unchanged while formatting (no spaces added or removed in text content).");
	ui.maxIndent = addRow(g, row, "Max indent level", spin(0, 1000, xmltoolsoptions.maxIndentLevel),
			"Maximum indentation level for pretty print. 0 means no limit.");
	ui.spacePreserve = addRow(g, row, "Apply xml:space=\"preserve\"", check(xmltoolsoptions.applySpacePreserve),
			"Do not reformat elements marked xml:space=\"preserve\".");

	g_signal_connect_swapped(viewStyles, "clicked", G_CALLBACK(+[](OptionsUi* u) { viewAnnotationStyles(u); }), &ui);
	gtk_widget_show_all(dlg);
	bool ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK;
	if (ok) {
		config.dbgLevel = static_cast<DBG_LEVEL>(num(ui.dbgLevel));
		xmltoolsoptions.errorDisplayMode = sel(ui.errMode);
		xmltoolsoptions.annotationStyle = num(ui.annotStyle);
		xmltoolsoptions.annotationHighlightStyle = num(ui.annotHlStyle);
		xmltoolsoptions.maxErrorsNum = num(ui.maxErrors);
		xmltoolsoptions.printXPathIndex = on(ui.xpathIndex);
		xmltoolsoptions.xpathOnStatusbar = on(ui.xpathStatus);
		xmltoolsoptions.identityAttributes = wide(gtk_entry_get_text(GTK_ENTRY(ui.identity)));
		xmltoolsoptions.dumpAttributeName = on(ui.dumpAttr);
		xmltoolsoptions.convertAmp = on(ui.amp);
		xmltoolsoptions.convertLt = on(ui.lt);
		xmltoolsoptions.convertGt = on(ui.gt);
		xmltoolsoptions.convertQuote = on(ui.quote);
		xmltoolsoptions.convertApos = on(ui.apos);
		xmltoolsoptions.formatingEngine = sel(ui.engine);
		xmltoolsoptions.ppAutoclose = on(ui.autoclose);
		xmltoolsoptions.ensureConformity = on(ui.conformity);
		xmltoolsoptions.maxIndentLevel = num(ui.maxIndent);
		xmltoolsoptions.applySpacePreserve = on(ui.spacePreserve);
	}
	gtk_widget_destroy(dlg);
	return ok;
}

// ================================================================ About
void gtkdlg::showAbout()
{
	GtkWidget* dlg = gtk_dialog_new_with_buttons("About XML Tools", parentWindow(), GTK_DIALOG_MODAL,
			"_Donate...", 1, "_Close", GTK_RESPONSE_CLOSE, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE);
	GtkWidget* c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
	gtk_container_set_border_width(GTK_CONTAINER(c), 12);
	gtk_box_set_spacing(GTK_BOX(c), 6);
	std::string text = "<b>XML Tools Plugin</b>\nversion " + u8(XMLTOOLS_VERSION_NUMBER) + "\n" + u8(XMLTOOLS_VERSION_STATUS) +
		"\n\nXML engine: libxml2 " LIBXML_DOTTED_VERSION ", libxslt " LIBXSLT_DOTTED_VERSION
		"\n\nBy Nicolas Crittin and the XML Tools contributors\nLinux port for Notepad++ for Linux";
	GtkWidget* l = gtk_label_new(nullptr);
	gtk_label_set_markup(GTK_LABEL(l), text.c_str());
	gtk_label_set_justify(GTK_LABEL(l), GTK_JUSTIFY_CENTER);
	gtk_box_pack_start(GTK_BOX(c), l, FALSE, FALSE, 0);
	std::string link = "<a href=\"" + u8(XMLTOOLS_HOMEPAGE_URL) + "\">" + u8(XMLTOOLS_HOMEPAGE_URL) + "</a>";
	GtkWidget* hl = gtk_label_new(nullptr);
	gtk_label_set_markup(GTK_LABEL(hl), link.c_str());
	gtk_box_pack_start(GTK_BOX(c), hl, FALSE, FALSE, 0);
	gtk_widget_show_all(dlg);
	while (gtk_dialog_run(GTK_DIALOG(dlg)) == 1)
		gtk_show_uri_on_window(GTK_WINDOW(dlg), PAYPAL_URL, GDK_CURRENT_TIME, nullptr);
	gtk_widget_destroy(dlg);
}

// ================================================================ Debug log
void gtkdlg::debugAppend(const wchar_t* text, bool newline)
{
	std::wstring add = text ? text : L"";
	if (newline) add += L"\n";
	g_debugLog += add;
	if (g_debugLog.size() > DEBUG_LOG_MAX) g_debugLog.erase(0, g_debugLog.size() - DEBUG_LOG_MAX / 2);
	if (g_debugView) {
		GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_debugView));
		GtkTextIter end;
		gtk_text_buffer_get_end_iter(b, &end);
		std::string s = u8(add);
		gtk_text_buffer_insert(b, &end, s.c_str(), -1);
	}
}

void gtkdlg::showDebugLog()
{
	static GtkWidget* win = nullptr;
	if (!win) {
		win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
		gtk_window_set_title(GTK_WINDOW(win), "XML Tools - Debug window");
		gtk_window_set_transient_for(GTK_WINDOW(win), parentWindow());
		gtk_window_set_default_size(GTK_WINDOW(win), 640, 400);
		g_signal_connect(win, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), nullptr);
		GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
		gtk_container_set_border_width(GTK_CONTAINER(box), 8);
		GtkWidget* sw = scrolledText(u8(g_debugLog), true, 400, 200);
		g_debugView = gtk_bin_get_child(GTK_BIN(sw));
		gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 0);
		GtkWidget* hint = label("Messages at or above the debug level set in Options (0 = trace ... 3 = errors) are logged here.");
		gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);
		GtkWidget* clear = gtk_button_new_with_mnemonic("C_lear");
		gtk_widget_set_halign(clear, GTK_ALIGN_END);
		gtk_box_pack_start(GTK_BOX(box), clear, FALSE, FALSE, 0);
		g_signal_connect(clear, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
			g_debugLog.clear();
			gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_debugView)), "", -1);
		}), nullptr);
		gtk_container_add(GTK_CONTAINER(win), box);
	}
	gtk_widget_show_all(win);
	gtk_window_present(GTK_WINDOW(win));
}
