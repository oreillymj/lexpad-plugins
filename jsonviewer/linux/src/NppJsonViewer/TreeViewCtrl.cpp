// JSON Viewer for Notepad++ for Linux: GTK tree. Node name/key/value/path logic follows the
// Win32 TreeViewCtrl.cpp of JSON Viewer (https://github.com/NPP-JSONViewer/JSON-Viewer, MIT).
#include "TreeViewCtrl.h"
#include <string>
#include "Define.h"

namespace {
enum { COL_TEXT, COL_NODE, N_COLS };

std::string to_utf8(const std::wstring& w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w.c_str()), static_cast<glong>(w.size()), nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}
}

TreeViewCtrl::~TreeViewCtrl()
{
	DeleteAllNodes();
	if (m_store) g_object_unref(m_store);
}

GtkWidget* TreeViewCtrl::Create()
{
	m_store = gtk_tree_store_new(N_COLS, G_TYPE_STRING, G_TYPE_POINTER);
	m_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(m_store));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(m_view), FALSE);
	gtk_tree_view_set_enable_tree_lines(GTK_TREE_VIEW(m_view), TRUE);
	gtk_tree_view_set_enable_search(GTK_TREE_VIEW(m_view), FALSE);
	GtkCellRenderer* r = gtk_cell_renderer_text_new();
	gtk_tree_view_append_column(GTK_TREE_VIEW(m_view), gtk_tree_view_column_new_with_attributes("", r, "text", COL_TEXT, NULL));
	m_scroll = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(m_scroll), GTK_SHADOW_IN);
	gtk_container_add(GTK_CONTAINER(m_scroll), m_view);
	return m_scroll;
}

auto TreeViewCtrl::InitTree() -> HTREEITEM
{
	DeleteAllNodes();
	return InsertNode(JSON_ROOT, -1, TVI_ROOT);
}

auto TreeViewCtrl::InsertNode(const std::wstring& text, LPARAM lparam, HTREEITEM parentNode) -> HTREEITEM
{
	auto* n = new _TREEITEM;
	n->text = text;
	n->lparam = lparam;
	if (parentNode == TVI_ROOT || !parentNode) {
		m_root = n;
	} else {
		n->parent = parentNode;
		parentNode->children.push_back(n);
	}
	++m_count;
	return n;
}

void TreeViewCtrl::UpdateNodeText(HTREEITEM node, const std::wstring& text)
{
	if (!node) return;
	node->text = text;
	if (node->inStore) gtk_tree_store_set(m_store, &node->iter, COL_TEXT, to_utf8(text).c_str(), -1);
}

void TreeViewCtrl::AddToStore(HTREEITEM node, GtkTreeIter* parent)
{
	if (!node->inStore) {
		gtk_tree_store_insert_with_values(m_store, &node->iter, parent, -1, COL_TEXT, to_utf8(node->text).c_str(), COL_NODE, node, -1);
		node->inStore = true;
	}
	for (HTREEITEM c : node->children) AddToStore(c, &node->iter);
}

void TreeViewCtrl::Sync()
{
	if (!m_root) return;
	// detach the model while filling it: much faster for big documents
	g_object_ref(m_store);
	gtk_tree_view_set_model(GTK_TREE_VIEW(m_view), nullptr);
	AddToStore(m_root, nullptr);
	gtk_tree_view_set_model(GTK_TREE_VIEW(m_view), GTK_TREE_MODEL(m_store));
	g_object_unref(m_store);
}

GtkTreePath* TreeViewCtrl::PathOf(HTREEITEM hti) const
{
	if (!hti || !hti->inStore) return nullptr;
	return gtk_tree_model_get_path(GTK_TREE_MODEL(m_store), &hti->iter);
}

bool TreeViewCtrl::IsExpanded(HTREEITEM node) const
{
	GtkTreePath* p = PathOf(node);
	bool r = p && gtk_tree_view_row_expanded(GTK_TREE_VIEW(m_view), p);
	if (p) gtk_tree_path_free(p);
	return r;
}

bool TreeViewCtrl::IsThisOrAnyChildExpanded(HTREEITEM node) const
{
	if (!node) return false;
	if (node != m_root && IsExpanded(node)) return true;
	for (HTREEITEM c : node->children)
		if (IsThisOrAnyChildExpanded(c)) return true;
	return false;
}

bool TreeViewCtrl::IsThisOrAnyChildCollapsed(HTREEITEM node) const
{
	if (!node) return false;
	if (!IsExpanded(node) && HasChild(node)) return true;
	for (HTREEITEM c : node->children)
		if (IsThisOrAnyChildCollapsed(c)) return true;
	return false;
}

void TreeViewCtrl::Expand(HTREEITEM node) const
{
	if (GtkTreePath* p = PathOf(node)) {
		gtk_tree_view_expand_row(GTK_TREE_VIEW(m_view), p, FALSE);
		gtk_tree_path_free(p);
	}
}

void TreeViewCtrl::ExpandAll(HTREEITEM node) const
{
	if (GtkTreePath* p = PathOf(node)) {
		gtk_tree_view_expand_row(GTK_TREE_VIEW(m_view), p, TRUE);
		gtk_tree_path_free(p);
	}
}

void TreeViewCtrl::Collapse(HTREEITEM node) const
{
	if (GtkTreePath* p = PathOf(node)) {
		gtk_tree_view_collapse_row(GTK_TREE_VIEW(m_view), p);
		gtk_tree_path_free(p);
	}
}

bool TreeViewCtrl::SelectItem(HTREEITEM hti, bool firstVisible) const
{
	GtkTreePath* p = PathOf(hti);
	if (!p) return false;
	gtk_tree_view_expand_to_path(GTK_TREE_VIEW(m_view), p);
	if (!firstVisible) gtk_tree_view_set_cursor(GTK_TREE_VIEW(m_view), p, nullptr, FALSE);
	gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(m_view), p, nullptr, FALSE, 0, 0);
	gtk_tree_path_free(p);
	return true;
}

auto TreeViewCtrl::GetNodeName(HTREEITEM hti, bool removeTrailingCount) const -> std::wstring
{
	if (!hti) return L"";
	std::wstring retVal = hti->text;
	// If it is an array or list then remove trailing {} or []
	if (removeTrailingCount && HasChild(hti)) {
		auto remove = [](std::wstring& input, const wchar_t ch) {
			wchar_t removeTill = ch == L'}' ? L'{' : L'[';
			while (!input.empty() && input.back() != removeTill) input.pop_back();
			if (!input.empty()) input.pop_back();   // remove { or [
			if (!input.empty()) input.pop_back();   // remove trailing space
		};
		if (retVal.ends_with(L"}")) remove(retVal, L'}');
		else if (retVal.ends_with(L"]")) remove(retVal, L']');
	}
	return retVal;
}

auto TreeViewCtrl::GetNodeKey(HTREEITEM hti) const -> std::wstring
{
	std::wstring retVal = GetNodeName(hti, true);
	auto pos = retVal.find(L" : ");
	if (pos != std::wstring::npos) retVal = retVal.substr(0, pos);
	return retVal;
}

auto TreeViewCtrl::GetNodeValue(HTREEITEM hti) const -> std::wstring
{
	std::wstring retVal = GetNodeName(hti, true);
	auto pos = retVal.find(L" : ");
	if (pos != std::wstring::npos) retVal = retVal.substr(pos + 3);
	return retVal;
}

auto TreeViewCtrl::GetNodePath(HTREEITEM hti) const -> std::wstring
{
	std::wstring wstrJsonPath;
	HTREEITEM hitTravel = hti;
	bool bArray = false;
	while (hitTravel != nullptr) {
		std::wstring nodeKey = GetNodeKey(hitTravel);
		if (!nodeKey.empty()) {
			// remove " from the beginning and end
			if (nodeKey[0] == L'"') nodeKey.erase(0, 1);
			if (!nodeKey.empty() && nodeKey[nodeKey.size() - 1] == L'"') nodeKey.pop_back();
			std::wstring separator = L".";
			if (!nodeKey.empty() && nodeKey[0] == L'[') {
				bArray = true;
				wstrJsonPath = nodeKey + separator + wstrJsonPath;
			} else {
				if (bArray) {
					bArray = false;
					separator.clear();
				}
				wstrJsonPath = nodeKey + separator + wstrJsonPath;
			}
		}
		hitTravel = GetParentItem(hitTravel);
	}
	if (!wstrJsonPath.empty()) wstrJsonPath.pop_back();   // trailing dot
	return wstrJsonPath;
}

auto TreeViewCtrl::GetNodePosition(HTREEITEM hti) const -> Position*
{
	if (!hti || hti->lparam == -1 || hti->lparam == 0) return nullptr;
	return reinterpret_cast<Position*>(hti->lparam);
}

HTREEITEM TreeViewCtrl::ItemFromPath(GtkTreePath* path) const
{
	GtkTreeIter it;
	if (!path || !gtk_tree_model_get_iter(GTK_TREE_MODEL(m_store), &it, path)) return nullptr;
	gpointer n = nullptr;
	gtk_tree_model_get(GTK_TREE_MODEL(m_store), &it, COL_NODE, &n, -1);
	return static_cast<HTREEITEM>(n);
}

HTREEITEM TreeViewCtrl::ItemAt(int x, int y) const
{
	GtkTreePath* p = nullptr;
	if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(m_view), x, y, &p, nullptr, nullptr, nullptr)) return nullptr;
	HTREEITEM r = ItemFromPath(p);
	gtk_tree_path_free(p);
	return r;
}

HTREEITEM TreeViewCtrl::GetSelection() const
{
	GtkTreeModel* model = nullptr;
	GtkTreeIter it;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(m_view)), &model, &it)) return nullptr;
	gpointer n = nullptr;
	gtk_tree_model_get(model, &it, COL_NODE, &n, -1);
	return static_cast<HTREEITEM>(n);
}

void TreeViewCtrl::SetSelection(HTREEITEM hItem) const
{
	if (!hItem) {
		gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(m_view)));
		return;
	}
	SelectItem(hItem);
}

/*
 * Get next item of current item on the TreeView.
 * If current item has a child (or children) item, next will be the first child item.
 * If current item has no child, next will be its sibling item.
 * If current item has no child and no sibling, next will be its parent's (parent's parent's ...) sibling item.
 * If current item's parent is ROOT and has no sibling item, it will return NULL.
 */
HTREEITEM TreeViewCtrl::NextItem(HTREEITEM htiCurrent, HTREEITEM htiNextRoot) const
{
	if (!htiCurrent) return nullptr;
	if (!htiCurrent->children.empty()) return htiCurrent->children.front();
	auto nextSibling = [](HTREEITEM n) -> HTREEITEM {
		if (!n->parent) return nullptr;
		auto& sib = n->parent->children;
		for (size_t i = 0; i + 1 < sib.size(); ++i)
			if (sib[i] == n) return sib[i + 1];
		return nullptr;
	};
	if (HTREEITEM s = nextSibling(htiCurrent)) return s;
	HTREEITEM htiParent = htiCurrent;
	while ((htiParent = htiParent->parent) != htiNextRoot && htiParent) {
		if (HTREEITEM s = nextSibling(htiParent)) return s;
	}
	return nullptr;
}

void TreeViewCtrl::SetFontScale(double factor) const
{
	static GtkCssProvider* css = nullptr;
	if (!css) {
		css = gtk_css_provider_new();
		gtk_style_context_add_provider(gtk_widget_get_style_context(m_view), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	}
	// base size from the desktop font (e.g. "Ubuntu Sans 11")
	double base = 10;
	gchar* font = nullptr;
	g_object_get(gtk_settings_get_default(), "gtk-font-name", &font, NULL);
	if (font) {
		PangoFontDescription* d = pango_font_description_from_string(font);
		if (pango_font_description_get_size(d) > 0) base = pango_font_description_get_size(d) / (double)PANGO_SCALE;
		pango_font_description_free(d);
		g_free(font);
	}
	gchar* rule = g_strdup_printf("treeview { font-size: %.1fpt; }", base * factor);
	gtk_css_provider_load_from_data(css, rule, -1, nullptr);
	g_free(rule);
}

void TreeViewCtrl::FreeNode(HTREEITEM node)
{
	for (HTREEITEM c : node->children) FreeNode(c);
	if (Position* p = GetNodePosition(node)) delete p;
	delete node;
}

void TreeViewCtrl::DeleteAllNodes()
{
	if (m_store) gtk_tree_store_clear(m_store);
	if (m_root) FreeNode(m_root);
	m_root = nullptr;
	m_count = 0;
}
