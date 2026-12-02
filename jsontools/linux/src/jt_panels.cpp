// JsonTools for Notepad++ for Linux: the docked JSON tree viewer and error list.
#include "jt_plugin.h"
#include "remespath.h"

namespace jtp {

namespace {

GtkWidget* button(const char* label, const char* tip)
{
	GtkWidget* b = gtk_button_new_with_mnemonic(label);
	gtk_widget_set_tooltip_text(b, tip);
	return b;
}

void registerPanel(GtkWidget* panel, Cmd cmd, const wchar_t* name, int where)
{
	g_object_ref_sink(panel);
	tTbData data {};
	data.hClient = panel;
	data.uMask = where;
	data.pszModuleName = L"JsonTools.so";
	data.pszName = name;
	data.dlgID = (int)cmd;
	::SendMessage(g_npp._nppHandle, NPPM_DMMREGASDCKDLG, 0, reinterpret_cast<LPARAM>(&data));
}

void trackVisibility(GtkWidget* panel, Cmd cmd)
{
	auto onShow = +[](GtkWidget*, gpointer c) { ::SendMessage(g_npp._nppHandle, NPPM_SETMENUITEMCHECK, cmdId((Cmd)GPOINTER_TO_INT(c)), TRUE); };
	auto onHide = +[](GtkWidget*, gpointer c) { ::SendMessage(g_npp._nppHandle, NPPM_SETMENUITEMCHECK, cmdId((Cmd)GPOINTER_TO_INT(c)), FALSE); };
	g_signal_connect(panel, "show", G_CALLBACK(onShow), GINT_TO_POINTER((int)cmd));
	g_signal_connect(panel, "hide", G_CALLBACK(onHide), GINT_TO_POINTER((int)cmd));
}

// ================================================================ error list
enum { E_SEV, E_LINE, E_MSG, E_PATH, E_POS, E_COLS };

struct ErrorPanel {
	GtkWidget* panel = nullptr;
	GtkWidget* title = nullptr;
	GtkListStore* store = nullptr;
	GtkTreeViewColumn* pathCol = nullptr;
	bool visible = false;
	bool showingSyntax = true;

	void create()
	{
		panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
		title = gtk_label_new("");
		gtk_label_set_xalign(GTK_LABEL(title), 0);
		gtk_widget_set_margin_start(title, 4);
		gtk_box_pack_start(GTK_BOX(panel), title, FALSE, FALSE, 2);
		store = gtk_list_store_new(E_COLS, G_TYPE_STRING, G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT64);
		GtkWidget* view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
		auto col = [&](const char* name, int c, bool expand) {
			GtkCellRenderer* r = gtk_cell_renderer_text_new();
			GtkTreeViewColumn* tc = gtk_tree_view_column_new_with_attributes(name, r, "text", c, nullptr);
			gtk_tree_view_column_set_resizable(tc, TRUE);
			gtk_tree_view_column_set_expand(tc, expand);
			gtk_tree_view_append_column(GTK_TREE_VIEW(view), tc);
			return tc;
		};
		col("Severity", E_SEV, false);
		col("Line", E_LINE, false);
		col("Description", E_MSG, true);
		pathCol = col("Path", E_PATH, false);
		g_signal_connect(view, "row-activated", G_CALLBACK(+[](GtkTreeView* v, GtkTreePath* p, GtkTreeViewColumn*, gpointer) {
			GtkTreeModel* m = gtk_tree_view_get_model(v);
			GtkTreeIter it;
			if (!gtk_tree_model_get_iter(m, &it, p)) return;
			gint64 pos = 0;
			gtk_tree_model_get(m, &it, E_POS, &pos, -1);
			gotoPos((size_t)pos);
			gtk_widget_grab_focus(static_cast<GtkWidget*>(curScintilla()));
		}), nullptr);
		GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
		gtk_container_add(GTK_CONTAINER(sw), view);
		gtk_box_pack_start(GTK_BOX(panel), sw, TRUE, TRUE, 0);
		gtk_widget_show_all(panel);
		trackVisibility(panel, CMD_ERRORS);
		g_signal_connect(panel, "show", G_CALLBACK(+[](GtkWidget*, gpointer p) { static_cast<ErrorPanel*>(p)->visible = true; }), this);
		g_signal_connect(panel, "hide", G_CALLBACK(+[](GtkWidget*, gpointer p) { static_cast<ErrorPanel*>(p)->visible = false; }), this);
		registerPanel(panel, CMD_ERRORS, L"JSON errors", DWS_DF_CONT_BOTTOM);
	}

	void fill(const std::vector<ErrorRow>& rows, const std::string& heading)
	{
		if (!panel) create();
		gtk_list_store_clear(store);
		bool anyPath = false;
		for (auto& r : rows) {
			GtkTreeIter it;
			gtk_list_store_append(store, &it);
			int line = (int)sci(SCI_LINEFROMPOSITION, (WPARAM)r.pos) + 1;
			gtk_list_store_set(store, &it, E_SEV, r.severity.c_str(), E_LINE, line, E_MSG, r.message.c_str(), E_PATH, r.path.c_str(), E_POS, (gint64)r.pos, -1);
			if (!r.path.empty()) anyPath = true;
		}
		gtk_tree_view_column_set_visible(pathCol, anyPath);
		std::string t = heading + ": " + std::to_string(rows.size()) + (rows.size() == 1 ? " problem" : " problems");
		gtk_label_set_text(GTK_LABEL(title), t.c_str());
	}

	void show()
	{
		if (!panel) create();
		::SendMessage(g_npp._nppHandle, NPPM_DMMSHOW, 0, reinterpret_cast<LPARAM>(panel));
	}
};

ErrorPanel g_errors;
std::vector<ErrorRow> g_lastLint;

// ================================================================ tree viewer
enum { T_LABEL, T_NODE, T_KEY, T_IS_INDEX, T_COLS };

std::string preview(const JNode& n)
{
	switch (n.type) {
		case ARR: return "[" + std::to_string(n.arr.size()) + "]";
		case OBJ: return "{" + std::to_string(n.obj.size()) + "}";
		case STR: {
			std::string s = strToString(n.s.size() > 300 ? n.s.substr(0, 300) : n.s, true);
			if (n.s.size() > 300) s += "...";
			return s;
		}
		default: return toString(n);
	}
}

struct TreeViewer {
	GtkWidget* panel = nullptr;
	GtkWidget* query = nullptr;
	GtkWidget* view = nullptr;
	GtkWidget* status = nullptr;
	GtkTreeStore* store = nullptr;
	bool visible = false;
	JP docJson;              // the parsed document
	JP shown;                // what the tree shows (docJson or a query result)
	size_t docOffset = 0;
	bool fromSelection = false;
	bool jsonLines = false;
	bool showingQuery = false;
	uintptr_t buffer = 0;

	void setStatus(const std::string& s) { if (status) gtk_label_set_text(GTK_LABEL(status), s.c_str()); }

	void addNode(GtkTreeIter* parent, const JP& node, const std::string& key, bool isIndex, bool isRoot)
	{
		GtkTreeIter it;
		gtk_tree_store_append(store, &it, parent);
		std::string label = isRoot ? (showingQuery ? "query result : " : (jsonLines ? "JSON Lines : " : "JSON : ")) + preview(*node)
		                           : key + " : " + preview(*node);
		gtk_tree_store_set(store, &it, T_LABEL, label.c_str(), T_NODE, node.get(), T_KEY, key.c_str(), T_IS_INDEX, isIndex, -1);
		if (node->isIterable() && node->length()) {
			GtkTreeIter dummy;   // children are added when the row is first expanded
			gtk_tree_store_append(store, &dummy, &it);
			gtk_tree_store_set(store, &dummy, T_LABEL, "", T_NODE, nullptr, -1);
		}
	}

	void loadChildren(GtkTreeIter* parent)
	{
		GtkTreeIter child;
		if (!gtk_tree_model_iter_children(GTK_TREE_MODEL(store), &child, parent)) return;
		gpointer np = nullptr;
		gtk_tree_model_get(GTK_TREE_MODEL(store), &child, T_NODE, &np, -1);
		if (np) return;   // already loaded
		gtk_tree_store_remove(store, &child);
		gpointer pp = nullptr;
		gtk_tree_model_get(GTK_TREE_MODEL(store), parent, T_NODE, &pp, -1);
		JNode* n = static_cast<JNode*>(pp);
		if (!n) return;
		if (n->type == ARR) for (size_t k = 0; k < n->arr.size(); ++k) addNode(parent, n->arr[k], std::to_string(k), true, false);
		else if (n->type == OBJ) for (auto& kv : n->obj.items) addNode(parent, kv.second, kv.first, false, false);
	}

	void show(const JP& root)
	{
		gtk_tree_store_clear(store);
		shown = root;
		if (!root) return;
		addNode(nullptr, root, "", false, true);
		GtkTreePath* p = gtk_tree_path_new_first();
		gtk_tree_view_expand_row(GTK_TREE_VIEW(view), p, FALSE);
		gtk_tree_path_free(p);
	}

	// the path of a row: (key, isIndex) from the root down
	std::string pathOf(GtkTreeIter* it, int style)
	{
		std::vector<std::pair<std::string, bool>> parts;
		GtkTreeIter cur = *it, par;
		while (gtk_tree_model_iter_parent(GTK_TREE_MODEL(store), &par, &cur)) {
			gchar* key = nullptr;
			gboolean idx = FALSE;
			gtk_tree_model_get(GTK_TREE_MODEL(store), &cur, T_KEY, &key, T_IS_INDEX, &idx, -1);
			parts.push_back({ key ? key : "", idx != FALSE });
			g_free(key);
			cur = par;
		}
		std::string path = style == 0 ? "" : "";
		for (auto p = parts.rbegin(); p != parts.rend(); ++p) path += p->second ? "[" + p->first + "]" : formatKey(p->first, style);
		if (path.empty() && style == 0) path = "@";
		return path;
	}

	JNode* nodeOf(GtkTreeIter* it)
	{
		gpointer np = nullptr;
		gtk_tree_model_get(GTK_TREE_MODEL(store), it, T_NODE, &np, -1);
		return static_cast<JNode*>(np);
	}

	bool selected(GtkTreeIter* it)
	{
		GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(view));
		return gtk_tree_selection_get_selected(sel, nullptr, it);
	}

	void onSelect()
	{
		GtkTreeIter it;
		if (!selected(&it) || buffer != currentBufferId()) return;
		JNode* n = nodeOf(&it);
		if (!n) return;
		gotoPos(docOffset + (size_t)n->position);
	}

	void contextMenu(GdkEventButton* ev)
	{
		GtkTreePath* p = nullptr;
		if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(view), (gint)ev->x, (gint)ev->y, &p, nullptr, nullptr, nullptr)) return;
		gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), p);
		gtk_tree_path_free(p);
		GtkWidget* menu = gtk_menu_new();
		auto item = [&](const char* label, void (*fn)(TreeViewer*, int), int arg) {
			GtkWidget* mi = gtk_menu_item_new_with_label(label);
			g_object_set_data(G_OBJECT(mi), "arg", GINT_TO_POINTER(arg));
			g_object_set_data(G_OBJECT(mi), "fn", reinterpret_cast<gpointer>(fn));
			g_signal_connect(mi, "activate", G_CALLBACK(+[](GtkMenuItem* m, gpointer tv) {
				auto f = reinterpret_cast<void (*)(TreeViewer*, int)>(g_object_get_data(G_OBJECT(m), "fn"));
				f(static_cast<TreeViewer*>(tv), GPOINTER_TO_INT(g_object_get_data(G_OBJECT(m), "arg")));
			}), this);
			gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
		};
		auto copyValue = [](TreeViewer* t, int) { GtkTreeIter it; if (t->selected(&it)) if (JNode* n = t->nodeOf(&it)) copyToClipboard(n->type == STR ? n->s : toString(*n)); };
		auto copyKey = [](TreeViewer* t, int) { GtkTreeIter it; if (t->selected(&it)) { gchar* k = nullptr; gtk_tree_model_get(GTK_TREE_MODEL(t->store), &it, T_KEY, &k, -1); copyToClipboard(k ? k : ""); g_free(k); } };
		auto copyPath = [](TreeViewer* t, int style) { GtkTreeIter it; if (t->selected(&it)) copyToClipboard(t->pathOf(&it, style)); };
		auto expandAll = [](TreeViewer* t, int) {
			GtkTreeIter it;
			if (!t->selected(&it)) return;
			GtkTreePath* p = gtk_tree_model_get_path(GTK_TREE_MODEL(t->store), &it);
			gtk_tree_view_expand_row(GTK_TREE_VIEW(t->view), p, TRUE);
			gtk_tree_path_free(p);
		};
		auto collapseAll = [](TreeViewer* t, int) {
			GtkTreeIter it;
			if (!t->selected(&it)) return;
			GtkTreePath* p = gtk_tree_model_get_path(GTK_TREE_MODEL(t->store), &it);
			gtk_tree_view_collapse_row(GTK_TREE_VIEW(t->view), p);
			gtk_tree_path_free(p);
		};
		item("Copy value", copyValue, 0);
		item("Copy key/index", copyKey, 0);
		item("Copy path (RemesPath)", copyPath, 0);
		item("Copy path (Python)", copyPath, 1);
		item("Copy path (JavaScript)", copyPath, 2);
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
		item("Expand all subtrees", expandAll, 0);
		item("Collapse all subtrees", collapseAll, 0);
		gtk_widget_show_all(menu);
		gtk_menu_popup_at_pointer(GTK_MENU(menu), reinterpret_cast<GdkEvent*>(ev));
	}

	std::string queryText()
	{
		GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(query));
		GtkTextIter s, e;
		gtk_text_buffer_get_bounds(b, &s, &e);
		gchar* t = gtk_text_buffer_get_text(b, &s, &e, FALSE);
		std::string r = t ? t : "";
		g_free(t);
		return r;
	}

	// re-parses the document; quiet: no prompts (e.g. when switching buffers)
	bool refresh(bool quiet)
	{
		DocJson d;
		bool ok = parseDocument(d, false, quiet);
		buffer = currentBufferId();
		showingQuery = false;
		if (!ok) {
			docJson = nullptr;
			gtk_tree_store_clear(store);
			shown = nullptr;
			setStatus("The document could not be parsed as JSON (see Show most recent syntax errors).");
			return false;
		}
		docJson = d.pr.json;
		docOffset = d.offset;
		fromSelection = d.fromSelection;
		jsonLines = d.jsonLines;
		show(docJson);
		std::string st = d.fromSelection ? "Showing the selected JSON" : (jsonLines ? "Showing the JSON Lines document" : "Showing the document");
		if (!d.pr.lint.empty()) st += " (" + std::to_string(d.pr.lint.size()) + " syntax problems)";
		setStatus(st);
		return true;
	}

	void submitQuery()
	{
		std::string q = queryText();
		if (q.find_first_not_of(" \t\r\n") == std::string::npos) return;
		if (!docJson || buffer != currentBufferId()) { if (!refresh(false)) return; }
		try {
			if (remesIsMutation(q)) {
				// edit the document: run the query on a fresh parse, then write the result back
				DocJson d;
				if (!parseDocument(d, false, true)) { message("The document could not be parsed, so the query can't change it.", "JsonTools", GTK_MESSAGE_ERROR); return; }
				remesSearch(q, d.pr.json);
				std::string eol = docEol(), out;
				if (d.jsonLines)
					for (auto& el : d.pr.json->arr) out += (g_settings.minimalWhitespaceCompression ? toString(*el, g_settings.sortKeys, ":", ",") : toString(*el, g_settings.sortKeys)) + eol;
				else out = format(*d.pr.json, g_settings.prettyOptions(eol));
				size_t e = d.fromSelection ? (size_t)sci(SCI_GETSELECTIONEND) : (size_t)sci(SCI_GETLENGTH);
				replaceRange(d.offset, e, out);
				if (d.fromSelection) sci(SCI_SETSEL, d.offset, d.offset + out.size());
				refresh(true);
				setStatus("The query changed the document.");
				return;
			}
			JP r = remesSearch(q, docJson);
			showingQuery = true;
			show(r);
			setStatus("Showing the query result (Refresh shows the document again).");
		}
		catch (const std::exception& e) {
			message(std::string("The query failed:\n") + e.what(), "JsonTools: RemesPath error", GTK_MESSAGE_ERROR);
		}
	}

	void saveResult()
	{
		if (!shown) return;
		newDocument(format(*shown, g_settings.prettyOptions(docEol())), L_JSON);
	}

	void create()
	{
		panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
		gtk_container_set_border_width(GTK_CONTAINER(panel), 3);
		query = gtk_text_view_new();
		gtk_text_view_set_monospace(GTK_TEXT_VIEW(query), TRUE);
		gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(query), GTK_WRAP_WORD_CHAR);
		gtk_widget_set_tooltip_text(query, "RemesPath query (Ctrl+Enter to submit), e.g. @.foo[0], @..id, @[@.price > 10]");
		gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(query)), "@", -1);
		GtkWidget* qsw = gtk_scrolled_window_new(nullptr, nullptr);
		gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(qsw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
		gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(qsw), 60);
		gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(qsw), GTK_SHADOW_IN);
		gtk_container_add(GTK_CONTAINER(qsw), query);
		gtk_box_pack_start(GTK_BOX(panel), qsw, FALSE, FALSE, 0);
		g_signal_connect(query, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* ev, gpointer p) -> gboolean {
			if ((ev->keyval == GDK_KEY_Return || ev->keyval == GDK_KEY_KP_Enter) && (ev->state & GDK_CONTROL_MASK)) {
				static_cast<TreeViewer*>(p)->submitQuery();
				return TRUE;
			}
			return FALSE;
		}), this);

		// the editor window's shortcuts (Ctrl+A, Ctrl+Enter...) would otherwise run before the
		// query box sees the keys: give the focused query box the first go
		g_signal_connect(query, "hierarchy-changed", G_CALLBACK(+[](GtkWidget* w, GtkWidget*, gpointer p) {
			GtkWidget* top = gtk_widget_get_toplevel(w);
			if (!GTK_IS_WINDOW(top) || g_object_get_data(G_OBJECT(top), "jt-keyhook")) return;
			g_object_set_data(G_OBJECT(top), "jt-keyhook", p);
			g_signal_connect(top, "key-press-event", G_CALLBACK(+[](GtkWidget* win, GdkEventKey* ev, gpointer tv) -> gboolean {
				auto t = static_cast<TreeViewer*>(tv);
				if (!t->query || gtk_window_get_focus(GTK_WINDOW(win)) != t->query) return FALSE;
				return gtk_window_propagate_key_event(GTK_WINDOW(win), ev);
			}), p);
		}), this);

		GtkWidget* row = gtk_flow_box_new();
		gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(row), GTK_SELECTION_NONE);
		gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(row), 8);
		GtkWidget* bSubmit = button("_Submit query", "Run the RemesPath query (Ctrl+Enter)");
		GtkWidget* bSave = button("Save query _result", "Open the tree's JSON in a new document");
		GtkWidget* bCsv = button("Query to _CSV", "Convert the tree's JSON to CSV");
		GtkWidget* bRefresh = button("Re_fresh", "Parse the document again and show it");
		for (GtkWidget* b : { bSubmit, bSave, bCsv, bRefresh }) gtk_container_add(GTK_CONTAINER(row), b);
		gtk_box_pack_start(GTK_BOX(panel), row, FALSE, FALSE, 0);
		g_signal_connect(bSubmit, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { static_cast<TreeViewer*>(p)->submitQuery(); }), this);
		g_signal_connect(bSave, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { static_cast<TreeViewer*>(p)->saveResult(); }), this);
		g_signal_connect(bCsv, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
			auto t = static_cast<TreeViewer*>(p);
			if (t->shown) jsonToCsvDialog(t->shown);
		}), this);
		g_signal_connect(bRefresh, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { static_cast<TreeViewer*>(p)->refresh(false); }), this);

		store = gtk_tree_store_new(T_COLS, G_TYPE_STRING, G_TYPE_POINTER, G_TYPE_STRING, G_TYPE_BOOLEAN);
		view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
		gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(view), FALSE);
		gtk_tree_view_set_enable_search(GTK_TREE_VIEW(view), TRUE);
		gtk_tree_view_set_search_column(GTK_TREE_VIEW(view), T_LABEL);
		GtkCellRenderer* r = gtk_cell_renderer_text_new();
		g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_END, nullptr);
		gtk_tree_view_append_column(GTK_TREE_VIEW(view), gtk_tree_view_column_new_with_attributes("", r, "text", T_LABEL, nullptr));
		g_signal_connect(view, "test-expand-row", G_CALLBACK(+[](GtkTreeView*, GtkTreeIter* it, GtkTreePath*, gpointer p) -> gboolean {
			static_cast<TreeViewer*>(p)->loadChildren(it);
			return FALSE;
		}), this);
		g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), "changed", G_CALLBACK(+[](GtkTreeSelection*, gpointer p) {
			static_cast<TreeViewer*>(p)->onSelect();
		}), this);
		g_signal_connect(view, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* ev, gpointer p) -> gboolean {
			if (ev->type == GDK_BUTTON_PRESS && ev->button == 3) { static_cast<TreeViewer*>(p)->contextMenu(ev); return TRUE; }
			return FALSE;
		}), this);
		GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
		gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
		gtk_container_add(GTK_CONTAINER(sw), view);
		gtk_box_pack_start(GTK_BOX(panel), sw, TRUE, TRUE, 0);

		status = gtk_label_new("");
		gtk_label_set_xalign(GTK_LABEL(status), 0);
		gtk_label_set_ellipsize(GTK_LABEL(status), PANGO_ELLIPSIZE_END);
		gtk_box_pack_start(GTK_BOX(panel), status, FALSE, FALSE, 0);

		gtk_widget_show_all(panel);
		trackVisibility(panel, CMD_TREE);
		g_signal_connect(panel, "show", G_CALLBACK(+[](GtkWidget*, gpointer p) { static_cast<TreeViewer*>(p)->visible = true; }), this);
		g_signal_connect(panel, "hide", G_CALLBACK(+[](GtkWidget*, gpointer p) { static_cast<TreeViewer*>(p)->visible = false; }), this);
		registerPanel(panel, CMD_TREE, L"JSON tree viewer", DWS_DF_CONT_RIGHT);
	}
};

TreeViewer g_tree;

}  // namespace

// ---------------------------------------------------------------- the panel API (jt_plugin.h)
void showErrors(const std::vector<ErrorRow>& rows, const std::string& title, bool show)
{
	g_errors.showingSyntax = false;
	g_errors.fill(rows, title);
	if (show) g_errors.show();
}

void setLintErrors(const std::vector<Lint>& lint, size_t offset)
{
	g_lastLint.clear();
	for (auto& l : lint) g_lastLint.push_back({ severityName(l.severity), l.message, (int64_t)offset + l.pos, "" });
	if (g_errors.panel && g_errors.visible && g_errors.showingSyntax) g_errors.fill(g_lastLint, "Syntax errors");
}

void showLastErrors()
{
	g_errors.showingSyntax = true;
	g_errors.fill(g_lastLint, "Syntax errors");
	g_errors.show();
}

void toggleTreeViewer()
{
	if (!g_tree.panel) g_tree.create();
	if (g_tree.visible) {
		::SendMessage(g_npp._nppHandle, NPPM_DMMHIDE, 0, reinterpret_cast<LPARAM>(g_tree.panel));
		return;
	}
	::SendMessage(g_npp._nppHandle, NPPM_DMMSHOW, 0, reinterpret_cast<LPARAM>(g_tree.panel));
	g_tree.refresh(false);
}

void refreshTreeViewer()
{
	if (g_tree.panel) g_tree.refresh(true);
}

bool treeViewerVisible() { return g_tree.panel && g_tree.visible; }

void onBufferActivated()
{
	if (treeViewerVisible() && g_tree.buffer != currentBufferId()) g_tree.refresh(true);
}

void shutdownPanels()
{
	g_tree.docJson = nullptr;
	g_tree.shown = nullptr;
}

}  // namespace jtp
