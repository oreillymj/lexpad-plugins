// FingerText for Notepad++ for Linux: the SnippetDock and the snippet insertion dialog in GTK,
// with upstream's class interfaces (Dialogs/SnippetDock.h, Dialogs/InsertionDialog.h) and the
// same behaviour as upstream's Win32 dialog procedures (Dialogs/SnippetDock.cpp and
// Dialogs/InsertionDialog.cpp): they call the same engine functions on the same events.
#include "PluginDefinition.h"
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <npp_linux.h>

extern NppData nppData;
extern DockingDlg snippetDock;
extern InsertionDlg insertionDlg;

namespace {

std::string utf8(const wchar_t* w)
{
	if (!w) return "";
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

// a new[]-allocated wide copy (the engine deletes these)
TCHAR* wide_copy(const std::string& s)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s.c_str(), -1, &n);
	TCHAR* r = new TCHAR[n + 1];
	for (glong i = 0; i < n; ++i) r[i] = (TCHAR)u[i];
	r[n] = 0;
	g_free(u);
	return r;
}

std::string crlf_to_lf(std::string s)
{
	std::string r;
	r.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i)
		if (!(s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n')) r += s[i];
	return r;
}

GtkWindow* main_window()
{
	GtkWidget* w = static_cast<GtkWidget*>(nppData._nppHandle);
	if (w && GTK_IS_WIDGET(w) && GTK_IS_WINDOW(gtk_widget_get_toplevel(w))) return GTK_WINDOW(gtk_widget_get_toplevel(w));
	return nullptr;
}

void focus_editor()
{
	GtkWidget* s = reinterpret_cast<GtkWidget*>(::SendMessage(nppData._nppHandle, NPPM_LINUX_SCINTILLAWIDGET, (WPARAM)-1, 0));
	if (s) gtk_widget_grab_focus(s);
}

void set_text_view(GtkWidget* tv, const std::string& s)
{
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv)), crlf_to_lf(s).c_str(), -1);
}

GtkWidget* read_only_text()
{
	GtkWidget* tv = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(tv), FALSE);
	gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(tv), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(tv), TRUE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_NONE);
	return tv;
}

GtkWidget* scrolled(GtkWidget* w, int minHeight)
{
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
	if (minHeight > 0) gtk_widget_set_size_request(sw, -1, minHeight);
	gtk_container_add(GTK_CONTAINER(sw), w);
	return sw;
}

GtkWidget* label(const char* t, bool dim = false)
{
	GtkWidget* l = gtk_label_new(t);
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	if (dim) gtk_style_context_add_class(gtk_widget_get_style_context(l), "dim-label");
	return l;
}

// list helpers (a one-column list store standing in for a Win32 list box)
int list_selected(GtkWidget* view)
{
	GtkTreeModel* m;
	GtkTreeIter it;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), &m, &it)) return -1;
	GtkTreePath* p = gtk_tree_model_get_path(m, &it);
	int i = gtk_tree_path_get_indices(p)[0];
	gtk_tree_path_free(p);
	return i;
}

std::string list_text(GtkListStore* store, int i)
{
	GtkTreeIter it;
	if (i < 0 || !gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(store), &it, nullptr, i)) return "";
	gchar* s = nullptr;
	gtk_tree_model_get(GTK_TREE_MODEL(store), &it, 0, &s, -1);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

void list_select(GtkWidget* view, int i, bool scroll = true)
{
	GtkTreePath* p = gtk_tree_path_new_from_indices(i, -1);
	gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), p);
	if (scroll) gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(view), p, nullptr, FALSE, 0, 0);
	gtk_tree_path_free(p);
}

GtkWidget* make_list(GtkListStore** storeOut)
{
	*storeOut = gtk_list_store_new(1, G_TYPE_STRING);
	GtkWidget* v = gtk_tree_view_new_with_model(GTK_TREE_MODEL(*storeOut));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(v), FALSE);
	gtk_tree_view_set_enable_search(GTK_TREE_VIEW(v), FALSE);
	GtkCellRenderer* r = gtk_cell_renderer_text_new();
	g_object_set(r, "family", "Monospace", nullptr);
	gtk_tree_view_append_column(GTK_TREE_VIEW(v), gtk_tree_view_column_new_with_attributes("", r, "text", 0, nullptr));
	return v;
}

}  // namespace

// ================================================================ SnippetDock
struct FtDockWidgets {
	GtkWidget* panel = nullptr;
	GtkWidget *openEditor, *createSel, *closeEditor;
	GtkWidget *mgmt, *hotspotRow, *filterRow;
	GtkWidget *newBtn, *editBtn, *saveBtn, *deleteBtn;
	GtkWidget *combo, *previewTrigger, *previewText, *count, *radioInsert, *radioEdit, *editHint, *filter;
	GtkWidget* list;
	GtkListStore* store;
	bool normalMode = true, loading = false;
	int insertMode = 1, selectMode = 0;
};

void DockingDlg::create(tTbData* data)
{
	if (_w) return;
	_w = new FtDockWidgets;
	FtDockWidgets* w = _w;
	w->panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_container_set_border_width(GTK_CONTAINER(w->panel), 4);
	GtkWidget* p = w->panel;

	w->openEditor = gtk_button_new_with_label("Open Snippet Editor");
	w->createSel = gtk_button_new_with_label("Create Snippet From Selection");
	w->closeEditor = gtk_button_new_with_label("Close Editor");
	gtk_box_pack_start(GTK_BOX(p), w->openEditor, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(p), w->createSel, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(p), w->closeEditor, FALSE, FALSE, 0);

	// snippet editor mode: management buttons and hotspot insertion
	w->mgmt = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	gtk_box_pack_start(GTK_BOX(w->mgmt), label("Snippet Management"), FALSE, FALSE, 2);
	GtkWidget* g = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(g), 2);
	gtk_grid_set_column_spacing(GTK_GRID(g), 2);
	gtk_grid_set_column_homogeneous(GTK_GRID(g), TRUE);
	w->newBtn = gtk_button_new_with_label("New Snippet");
	w->editBtn = gtk_button_new_with_label("Edit Selected");
	w->saveBtn = gtk_button_new_with_label("Save Current Snippet");
	w->deleteBtn = gtk_button_new_with_label("Delete Selected");
	GtkWidget* importBtn = gtk_button_new_with_label("Import ftd File");
	GtkWidget* exportBtn = gtk_button_new_with_label("Export Current List");
	GtkWidget* exportAllBtn = gtk_button_new_with_label("Export All");
	gtk_grid_attach(GTK_GRID(g), w->newBtn, 0, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(g), w->editBtn, 0, 1, 1, 1);
	gtk_grid_attach(GTK_GRID(g), w->saveBtn, 1, 1, 1, 1);
	gtk_grid_attach(GTK_GRID(g), w->deleteBtn, 0, 2, 1, 1);
	gtk_grid_attach(GTK_GRID(g), importBtn, 0, 3, 1, 1);
	gtk_grid_attach(GTK_GRID(g), exportBtn, 0, 4, 1, 1);
	gtk_grid_attach(GTK_GRID(g), exportAllBtn, 1, 4, 1, 1);
	gtk_box_pack_start(GTK_BOX(w->mgmt), g, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(p), w->mgmt, FALSE, FALSE, 0);

	w->hotspotRow = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	gtk_box_pack_start(GTK_BOX(w->hotspotRow), label("Hotspots and Special Symbols"), FALSE, FALSE, 2);
	GtkWidget* hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	GtkWidget* insertHs = gtk_button_new_with_label("Insert");
	w->combo = gtk_combo_box_text_new();
	for (const char* t : {"Final Caret Position $[0[]0]", "Regular Hotspot $[![]!]", "Keyword (key)", "Chain Snippet (cha)", "Command (run)",
	                      "Option (opt)", "List (lis)", "Evaluation (eva)", "End of Snippet [>END<]"})
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->combo), t);
	gtk_combo_box_set_active(GTK_COMBO_BOX(w->combo), 0);
	gtk_box_pack_start(GTK_BOX(hb), insertHs, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(hb), w->combo, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(w->hotspotRow), hb, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(p), w->hotspotRow, FALSE, FALSE, 0);

	// preview
	gtk_box_pack_start(GTK_BOX(p), label("Preview"), FALSE, FALSE, 2);
	w->previewTrigger = gtk_entry_new();
	gtk_editable_set_editable(GTK_EDITABLE(w->previewTrigger), FALSE);
	gtk_widget_set_can_focus(w->previewTrigger, FALSE);
	gtk_box_pack_start(GTK_BOX(p), w->previewTrigger, FALSE, FALSE, 0);
	w->previewText = read_only_text();
	gtk_box_pack_start(GTK_BOX(p), scrolled(w->previewText, 140), FALSE, FALSE, 0);

	// filter (snippet editor mode)
	w->filterRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_box_pack_start(GTK_BOX(w->filterRow), label("Filter"), FALSE, FALSE, 0);
	w->filter = gtk_entry_new();
	gtk_widget_set_tooltip_text(w->filter, "Leading space: the TriggerText starts with this; trailing space: ends with it");
	gtk_box_pack_start(GTK_BOX(w->filterRow), w->filter, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(p), w->filterRow, FALSE, FALSE, 0);

	// list header: count, insert/edit mode (normal) or the double-click hint (editor)
	GtkWidget* lh = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(lh), label("Snippet List"), FALSE, FALSE, 0);
	w->count = label("", true);
	gtk_box_pack_start(GTK_BOX(lh), w->count, FALSE, FALSE, 0);
	w->radioInsert = gtk_radio_button_new_with_label(nullptr, "Insert");
	w->radioEdit = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(w->radioInsert), "Edit");
	gtk_widget_set_tooltip_text(w->radioInsert, "Double-click inserts the snippet");
	gtk_widget_set_tooltip_text(w->radioEdit, "Double-click opens the snippet in the snippet editor");
	gtk_box_pack_end(GTK_BOX(lh), w->radioEdit, FALSE, FALSE, 0);
	gtk_box_pack_end(GTK_BOX(lh), w->radioInsert, FALSE, FALSE, 0);
	w->editHint = label("(Double-click to edit)", true);
	gtk_box_pack_end(GTK_BOX(lh), w->editHint, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(p), lh, FALSE, FALSE, 2);

	w->list = make_list(&w->store);
	gtk_box_pack_start(GTK_BOX(p), scrolled(w->list, 120), TRUE, TRUE, 0);

	// ---- events (as upstream's run_dlgProc)
	auto onClick = [](GtkWidget* b, void (*f)()) { g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkButton*, gpointer fp) { reinterpret_cast<void (*)()>(fp)(); }), (gpointer)f); };
	onClick(w->editBtn, [] { editSnippet(); });
	onClick(w->saveBtn, [] { triggerSave(); });
	onClick(w->closeEditor, [] { closeEditor(); });
	onClick(w->newBtn, [] { selectionToSnippet(true); });
	onClick(w->createSel, [] { selectionToSnippet(); });
	onClick(w->deleteBtn, [] { deleteSnippet(); });
	onClick(importBtn, [] { importSnippetsOnly(); });
	onClick(exportBtn, [] { exportSnippets(false); });
	onClick(exportAllBtn, [] { exportSnippets(true); });
	onClick(insertHs, [] { snippetDock.insertHotspot(); });
	g_signal_connect(w->openEditor, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
		if (static_cast<FtDockWidgets*>(d)->selectMode) editSnippet();
		else selectionToSnippet(true);
	}), w);
	g_signal_connect(w->radioInsert, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
		if (gtk_toggle_button_get_active(b)) snippetDock.switchInsertMode(1);
	}), nullptr);
	g_signal_connect(w->radioEdit, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
		if (gtk_toggle_button_get_active(b)) snippetDock.switchInsertMode(0);
	}), nullptr);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->list)), "changed", G_CALLBACK(+[](GtkTreeSelection*, gpointer d) {
		auto* x = static_cast<FtDockWidgets*>(d);
		if (x->loading || list_selected(x->list) < 0) return;
		showPreview();
		gtk_button_set_label(GTK_BUTTON(x->openEditor), "Open selected snippet in Editor");
		x->selectMode = 1;
		gtk_widget_set_sensitive(x->editBtn, TRUE);
		gtk_widget_set_sensitive(x->deleteBtn, TRUE);
	}), w);
	g_signal_connect(w->list, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath*, GtkTreeViewColumn*, gpointer d) {
		auto* x = static_cast<FtDockWidgets*>(d);
		if (x->normalMode && x->insertMode) insertSnippet();
		else editSnippet();
	}), w);
	g_signal_connect(w->filter, "changed", G_CALLBACK(+[](GtkEditable* e, gpointer d) {
		auto* x = static_cast<FtDockWidgets*>(d);
		if (x->loading || !gtk_widget_has_focus(GTK_WIDGET(e))) return;
		// a leading space anchors the start of the TriggerText, a trailing one its end
		std::string t = gtk_entry_get_text(GTK_ENTRY(e));
		if (t.empty()) {
			updateDockItems(true, false, "%", true, false);
			return;
		}
		bool lead = t[0] == ' ';
		bool trail = t.size() > 1 && t.back() == ' ';
		std::string key = lead ? t.substr(1) : "%" + t;
		if (trail) key.pop_back();
		else key += "%";
		std::vector<char> k(key.begin(), key.end());
		k.push_back(0);
		updateDockItems(true, false, k.data(), true, false, true);
	}), w);

	gtk_widget_show_all(p);
	switchDock(true);
	data->hClient = p;
	data->pszName = L"SnippetDock";
}

bool DockingDlg::isVisible() const { return _w && gtk_widget_get_visible(_w->panel); }

void DockingDlg::display(bool toShow)
{
	if (!_w) return;
	::SendMessage(_hParent ? _hParent : nppData._nppHandle, toShow ? NPPM_DMMSHOW : NPPM_DMMHIDE, 0, (LPARAM)_w->panel);
	if (toShow) gtk_widget_grab_focus(_w->list);
}

void DockingDlg::addDockItem(wchar_t* dockItem)
{
	if (!_w) return;
	_w->loading = true;
	GtkTreeIter it;
	gtk_list_store_insert(_w->store, &it, 0);   // LB_INSERTSTRING at 0, as upstream
	gtk_list_store_set(_w->store, &it, 0, utf8(dockItem).c_str(), -1);
	_w->loading = false;
}

void DockingDlg::clearDock()
{
	if (!_w) return;
	_w->loading = true;
	gtk_list_store_clear(_w->store);
	_w->loading = false;
	gtk_button_set_label(GTK_BUTTON(_w->openEditor), "Open Snippet Editor");
	_w->selectMode = 0;
	gtk_widget_set_sensitive(_w->editBtn, FALSE);
	gtk_widget_set_sensitive(_w->deleteBtn, FALSE);
}

void DockingDlg::setDlgText(int dlg, TCHAR* showText)
{
	if (!_w) return;
	std::string t = utf8(showText);
	if (dlg == IDC_PREVIEW_EDIT) gtk_entry_set_text(GTK_ENTRY(_w->previewTrigger), crlf_to_lf(t).c_str());
	else if (dlg == ID_SNIPSHOW_EDIT) set_text_view(_w->previewText, t);
	else if (dlg == IDC_SNIPPET_COUNT) gtk_label_set_text(GTK_LABEL(_w->count), t.c_str());
}

void DockingDlg::toggleSave(bool buttonOn)
{
	if (_w) gtk_widget_set_sensitive(_w->saveBtn, buttonOn);
}

int DockingDlg::getSelection()
{
	if (!_w) return -1;
	return list_selected(_w->list);
}

void DockingDlg::switchInsertMode(int insert)
{
	if (!_w) return;
	_w->insertMode = insert;
	_w->loading = true;
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(insert ? _w->radioInsert : _w->radioEdit), TRUE);
	_w->loading = false;
	writeInsertMode(insert);
}

void DockingDlg::updateSnippetCount(wchar_t* count)
{
	if (_w) gtk_label_set_text(GTK_LABEL(_w->count), utf8(count).c_str());
}

void DockingDlg::insertHotspot()
{
	if (!_w) return;
	insertTagSign(gtk_combo_box_get_active(GTK_COMBO_BOX(_w->combo)));
	focus_editor();
}

void DockingDlg::switchDock(bool toNormal)
{
	if (!_w) return;
	_w->normalMode = toNormal;
	for (GtkWidget* x : {_w->openEditor, _w->createSel, _w->radioInsert, _w->radioEdit}) gtk_widget_set_visible(x, toNormal);
	for (GtkWidget* x : {_w->closeEditor, _w->mgmt, _w->hotspotRow, _w->filterRow, _w->editHint}) gtk_widget_set_visible(x, !toNormal);
}

void DockingDlg::selectSnippetList(int selection)
{
	if (!_w) return;
	if (selection < 0) gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(_w->list)));
	else list_select(_w->list, selection);
}

int DockingDlg::searchSnippetList(wchar_t* key)
{
	if (!_w) return -1;
	std::string k = utf8(key);
	int n = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(_w->store), nullptr);
	for (int i = 0; i < n; ++i)
		if (g_ascii_strcasecmp(list_text(_w->store, i).c_str(), k.c_str()) == 0) return i;   // LB_FINDSTRINGEXACT
	return -1;
}

int DockingDlg::getTopIndex()
{
	if (!_w) return 0;
	GtkTreePath *a = nullptr, *b = nullptr;
	int r = 0;
	if (gtk_tree_view_get_visible_range(GTK_TREE_VIEW(_w->list), &a, &b)) r = gtk_tree_path_get_indices(a)[0];
	if (a) gtk_tree_path_free(a);
	if (b) gtk_tree_path_free(b);
	return r;
}

void DockingDlg::setTopIndex(int index)
{
	if (!_w || index < 0) return;
	if (index >= gtk_tree_model_iter_n_children(GTK_TREE_MODEL(_w->store), nullptr)) return;
	GtkTreePath* p = gtk_tree_path_new_from_indices(index, -1);
	gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(_w->list), p, nullptr, TRUE, 0, 0);
	gtk_tree_path_free(p);
}

void DockingDlg::getSelectText(TCHAR*& buffer, int index)
{
	// as upstream: the selected item, or the first
	int i = _w ? list_selected(_w->list) : -1;
	if (i <= 0) i = 0;
	buffer = wide_copy(_w ? list_text(_w->store, i) : "");
}

// ================================================================ insertion dialog
struct FtInsertionWidgets {
	GtkWidget* win;
	GtkWidget *edit, *hint, *highlight, *post, *more, *body, *list, *preview, *desc;
	GtkListStore* store;
	bool expanded = true, loading = false, hiding = false;
};

static void insertion_hide_and_clear()
{
	insertionDlg.clearList();
	insertionDlg.clearText();
	insertionDlg.display(false);
}

void InsertionDlg::create()
{
	if (_w) return;
	_w = new FtInsertionWidgets;
	FtInsertionWidgets* w = _w;
	w->win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(w->win), "FingerText - Insert Snippet");
	gtk_window_set_transient_for(GTK_WINDOW(w->win), main_window());
	gtk_window_set_type_hint(GTK_WINDOW(w->win), GDK_WINDOW_TYPE_HINT_DIALOG);
	gtk_window_set_skip_taskbar_hint(GTK_WINDOW(w->win), TRUE);
	gtk_window_set_position(GTK_WINDOW(w->win), GTK_WIN_POS_CENTER_ON_PARENT);
	gtk_window_set_default_size(GTK_WINDOW(w->win), 560, -1);
	g_signal_connect(w->win, "delete-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer) -> gboolean {
		insertion_hide_and_clear();
		return TRUE;
	}), nullptr);

	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_container_set_border_width(GTK_CONTAINER(box), 6);
	gtk_container_add(GTK_CONTAINER(w->win), box);
	w->edit = gtk_entry_new();
	gtk_box_pack_start(GTK_BOX(box), w->edit, FALSE, FALSE, 0);

	GtkWidget* hintRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	w->more = gtk_button_new_with_label("less");
	gtk_widget_set_focus_on_click(w->more, FALSE);
	gtk_box_pack_start(GTK_BOX(hintRow), w->more, FALSE, FALSE, 0);
	w->hint = label("", true);
	w->highlight = label("");
	w->post = label("", true);
	PangoAttrList* bold = pango_attr_list_new();
	pango_attr_list_insert(bold, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
	pango_attr_list_insert(bold, pango_attr_family_new("Monospace"));
	gtk_label_set_attributes(GTK_LABEL(w->highlight), bold);
	pango_attr_list_unref(bold);
	gtk_widget_set_margin_start(w->hint, 8);
	gtk_box_pack_start(GTK_BOX(hintRow), w->hint, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(hintRow), w->highlight, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(hintRow), w->post, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), hintRow, FALSE, FALSE, 0);

	w->body = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
	w->list = make_list(&w->store);
	gtk_paned_pack1(GTK_PANED(w->body), scrolled(w->list, 300), FALSE, FALSE);
	GtkWidget* right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	w->preview = read_only_text();
	gtk_box_pack_start(GTK_BOX(right), scrolled(w->preview, 230), TRUE, TRUE, 0);
	w->desc = gtk_entry_new();
	gtk_editable_set_editable(GTK_EDITABLE(w->desc), FALSE);
	gtk_widget_set_can_focus(w->desc, FALSE);
	gtk_box_pack_start(GTK_BOX(right), w->desc, FALSE, FALSE, 0);
	gtk_paned_pack2(GTK_PANED(w->body), right, TRUE, FALSE);
	gtk_paned_set_position(GTK_PANED(w->body), 180);
	gtk_box_pack_start(GTK_BOX(box), w->body, TRUE, TRUE, 0);

	// ---- events (upstream's SubWndProcEdit/SubWndProcList and run_dlgProc)
	g_signal_connect(w->edit, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer) -> gboolean {
		switch (e->keyval) {
		case GDK_KEY_Tab: case GDK_KEY_ISO_Left_Tab: triggerDiagInsertion(); return TRUE;
		case GDK_KEY_Down: ::setListTarget(); return TRUE;
		case GDK_KEY_Return: case GDK_KEY_KP_Enter:
			insertionDlg.insertSnippet();
			insertion_hide_and_clear();
			return TRUE;
		case GDK_KEY_Escape: insertion_hide_and_clear(); return TRUE;
		}
		return FALSE;
	}), nullptr);
	g_signal_connect(w->edit, "key-release-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer) -> gboolean {
		switch (e->keyval) {
		case GDK_KEY_Tab: case GDK_KEY_ISO_Left_Tab: case GDK_KEY_Down: case GDK_KEY_Return: case GDK_KEY_KP_Enter: case GDK_KEY_Escape:
			return FALSE;
		}
		updateInsertionDialogHint();
		return FALSE;
	}), nullptr);
	g_signal_connect(w->list, "key-press-event", G_CALLBACK(+[](GtkWidget* v, GdkEventKey* e, gpointer) -> gboolean {
		switch (e->keyval) {
		case GDK_KEY_Tab: case GDK_KEY_ISO_Left_Tab: ::setTextTarget(true); return TRUE;
		case GDK_KEY_Up:
			if (list_selected(v) <= 0) { ::setTextTarget(false); return TRUE; }
			return FALSE;
		case GDK_KEY_Return: case GDK_KEY_KP_Enter:
			insertionDlg.insertSnippet();
			insertion_hide_and_clear();
			return TRUE;
		case GDK_KEY_Escape: insertion_hide_and_clear(); return TRUE;
		}
		return FALSE;
	}), nullptr);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->list)), "changed", G_CALLBACK(+[](GtkTreeSelection*, gpointer d) {
		auto* x = static_cast<FtInsertionWidgets*>(d);
		if (!x->loading && list_selected(x->list) >= 0) showPreview(false, true);
	}), w);
	g_signal_connect(w->more, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { insertionDlg.changeExpand(); }), nullptr);
	// leaving the dialog closes it (upstream: WM_ACTIVATE inactive)
	g_signal_connect(w->win, "notify::is-active", G_CALLBACK(+[](GObject* o, GParamSpec*, gpointer d) {
		auto* x = static_cast<FtInsertionWidgets*>(d);
		if (gtk_window_is_active(GTK_WINDOW(o))) {
			gtk_label_set_text(GTK_LABEL(x->highlight), "");
			gtk_label_set_text(GTK_LABEL(x->post), "");
			gtk_label_set_text(GTK_LABEL(x->hint), "Type the TriggerText of the snippet and press TAB to insert.");
			updateDockItems(true, false, "%", false, true);
		} else if (gtk_widget_get_visible(GTK_WIDGET(o)) && !x->hiding) {
			insertion_hide_and_clear();
		}
	}), w);
	gtk_widget_show_all(box);
}

void InsertionDlg::doDialog(int initialState)
{
	bool first = !_w;
	create();
	if (first) {
		_w->expanded = initialState == 1;
		gtk_button_set_label(GTK_BUTTON(_w->more), _w->expanded ? "less" : "more");
		gtk_widget_set_visible(_w->body, _w->expanded);
	}
	gtk_window_resize(GTK_WINDOW(_w->win), 560, 1);
	gtk_window_present(GTK_WINDOW(_w->win));
	gtk_widget_grab_focus(_w->edit);
}

bool InsertionDlg::isVisible() const { return _w && gtk_widget_get_visible(_w->win); }

void InsertionDlg::display(bool toShow)
{
	if (!_w) return;
	if (toShow) {
		gtk_window_present(GTK_WINDOW(_w->win));
		return;
	}
	_w->hiding = true;
	gtk_widget_hide(_w->win);
	_w->hiding = false;
	focus_editor();
}

void InsertionDlg::changeExpand()
{
	if (!_w) return;
	_w->expanded = !_w->expanded;
	gtk_button_set_label(GTK_BUTTON(_w->more), _w->expanded ? "less" : "more");
	gtk_widget_set_visible(_w->body, _w->expanded);
	setInsertionDialogState(_w->expanded ? 1 : 0);
	gtk_window_resize(GTK_WINDOW(_w->win), 560, 1);
	gtk_widget_grab_focus(_w->edit);
}

TCHAR* InsertionDlg::getEditText() { return wide_copy(_w ? gtk_entry_get_text(GTK_ENTRY(_w->edit)) : ""); }

int InsertionDlg::getEditPos() { return _w ? gtk_editable_get_position(GTK_EDITABLE(_w->edit)) : 0; }

void InsertionDlg::addDockItem(wchar_t* dockItem)
{
	if (!_w) return;
	// a sorted list (LBS_SORT upstream)
	std::string t = utf8(dockItem);
	gchar* key = g_utf8_casefold(t.c_str(), -1);
	int n = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(_w->store), nullptr), pos = n;
	for (int i = 0; i < n; ++i) {
		gchar* other = g_utf8_casefold(list_text(_w->store, i).c_str(), -1);
		bool before = g_utf8_collate(key, other) < 0;
		g_free(other);
		if (before) { pos = i; break; }
	}
	g_free(key);
	_w->loading = true;
	GtkTreeIter it;
	gtk_list_store_insert(_w->store, &it, pos);
	gtk_list_store_set(_w->store, &it, 0, t.c_str(), -1);
	_w->loading = false;
}

void InsertionDlg::clearList()
{
	if (!_w) return;
	_w->loading = true;
	gtk_list_store_clear(_w->store);
	_w->loading = false;
}

void InsertionDlg::clearText()
{
	if (!_w) return;
	gtk_entry_set_text(GTK_ENTRY(_w->edit), "");
	set_text_view(_w->preview, "");
}

bool InsertionDlg::insertSnippet()
{
	if (!_w) return false;
	std::string t = gtk_entry_get_text(GTK_ENTRY(_w->edit));
	std::vector<char> b(t.begin(), t.end());
	b.push_back(0);
	return diagActivate(b.data());
}

bool InsertionDlg::completeSnippets()
{
	if (!_w) return false;
	if (gtk_tree_model_iter_n_children(GTK_TREE_MODEL(_w->store), nullptr) > 0) list_select(_w->list, 0);
	showPreview(false, true);
	gtk_editable_set_position(GTK_EDITABLE(_w->edit), -1);
	return false;
}

void InsertionDlg::setTextTarget(bool fromTab)
{
	if (!_w) return;
	if (fromTab || list_selected(_w->list) == 0) {
		gtk_widget_grab_focus(_w->edit);
		gtk_editable_select_region(GTK_EDITABLE(_w->edit), -1, -1);
		gtk_editable_set_position(GTK_EDITABLE(_w->edit), -1);
	}
}

void InsertionDlg::setListTarget()
{
	if (!_w || gtk_tree_model_iter_n_children(GTK_TREE_MODEL(_w->store), nullptr) <= 0) return;
	gtk_widget_grab_focus(_w->list);
	list_select(_w->list, 0);
}

void InsertionDlg::getSelectText(TCHAR*& buffer, int index)
{
	int i = _w ? list_selected(_w->list) : -1;
	if (i <= 0) i = 0;
	buffer = wide_copy(_w ? list_text(_w->store, i) : "");
}

void InsertionDlg::setDlgText(int dlg, TCHAR* showText)
{
	if (!_w) return;
	std::string t = utf8(showText);
	switch (dlg) {
	case IDC_INSERTION_EDIT: gtk_entry_set_text(GTK_ENTRY(_w->edit), t.c_str()); break;
	case IDC_INSERTION_PREVIEW: set_text_view(_w->preview, t); break;
	case IDC_INSERTION_DES: gtk_entry_set_text(GTK_ENTRY(_w->desc), crlf_to_lf(t).c_str()); break;
	case IDC_INSERTION_HINT: gtk_label_set_text(GTK_LABEL(_w->hint), t.c_str()); break;
	case IDC_INSERTION_HINT_HIGHLIGHT: gtk_label_set_text(GTK_LABEL(_w->highlight), t.c_str()); break;
	case IDC_INSERTION_HINT_POST: gtk_label_set_text(GTK_LABEL(_w->post), t.c_str()); break;
	}
}

void InsertionDlg::updateInsertionHint()
{
	if (!_w || !gtk_widget_has_focus(_w->edit)) return;
	std::string t = gtk_entry_get_text(GTK_ENTRY(_w->edit));
	if (!t.empty()) {
		// the TriggerText is what comes before a "(" (parameters follow it)
		std::string key = t.substr(0, t.find('(')) + "%";
		std::vector<char> k(key.begin(), key.end());
		k.push_back(0);
		updateDockItems(true, false, k.data(), false, true);
	} else {
		updateDockItems(true, false, "%", false, true);
		gtk_label_set_text(GTK_LABEL(_w->highlight), "");
		gtk_label_set_text(GTK_LABEL(_w->post), "");
		gtk_label_set_text(GTK_LABEL(_w->hint), "Type the TriggerText of the snippet and press TAB to insert.");
	}
}
