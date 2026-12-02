// JSON Viewer for Notepad++ for Linux: the JSON tree, as a GtkTreeView.
// Same interface and node semantics as the Win32 TreeViewCtrl (HTREEITEM handles, node text
// "key : value", array/object nodes suffixed with "[n]" / "{n}", LPARAM = Position*).
// Nodes are kept in memory while the parser inserts them and copied into the GtkTreeStore in one
// pass by Sync(), which keeps large documents fast.
#pragma once
#include <string>
#include <vector>
#include <gtk/gtk.h>
#include <windows.h>
#include <commctrl.h>
#include "JsonNode.h"

struct _TREEITEM {
	std::wstring text;
	LPARAM lparam = -1;
	_TREEITEM* parent = nullptr;
	std::vector<_TREEITEM*> children;
	GtkTreeIter iter {};
	bool inStore = false;
};

#define TVI_ROOT (reinterpret_cast<HTREEITEM>(static_cast<intptr_t>(-0x10000)))

class TreeViewCtrl
{
	GtkTreeStore* m_store = nullptr;
	GtkWidget* m_view = nullptr;
	GtkWidget* m_scroll = nullptr;
	HTREEITEM m_root = nullptr;
	unsigned m_count = 0;

public:
	TreeViewCtrl() = default;
	~TreeViewCtrl();

	GtkWidget* Create();   // returns the scrolled tree; Widget() is the GtkTreeView itself
	GtkWidget* Widget() const { return m_view; }

	auto InitTree() -> HTREEITEM;
	auto InsertNode(const std::wstring& text, LPARAM lparam, HTREEITEM parentNode) -> HTREEITEM;
	void UpdateNodeText(HTREEITEM node, const std::wstring& text);
	void Sync();   // copy nodes added since the last Sync into the view

	auto GetNodeCount() const -> unsigned int { return m_count; }
	bool IsExpanded(HTREEITEM node) const;
	bool IsThisOrAnyChildExpanded(HTREEITEM node) const;
	bool IsThisOrAnyChildCollapsed(HTREEITEM node) const;
	void Expand(HTREEITEM node) const;
	void ExpandAll(HTREEITEM node) const;
	void Collapse(HTREEITEM node) const;

	HTREEITEM GetRoot() const { return m_root; }
	bool SelectItem(HTREEITEM hti, bool firstVisible = false) const;
	bool HasChild(HTREEITEM hti) const { return hti && !hti->children.empty(); }

	auto GetNodeName(HTREEITEM hti, bool removeTrailingCount) const -> std::wstring;
	auto GetNodeKey(HTREEITEM hti) const -> std::wstring;
	auto GetNodeValue(HTREEITEM hti) const -> std::wstring;
	auto GetNodePath(HTREEITEM hti) const -> std::wstring;
	auto GetNodePosition(HTREEITEM hti) const -> Position*;

	HTREEITEM GetSelection() const;
	void SetSelection(HTREEITEM hItem) const;
	HTREEITEM GetParentItem(HTREEITEM hti) const { return hti ? hti->parent : nullptr; }
	HTREEITEM NextItem(HTREEITEM htiCurrent, HTREEITEM htiNextRoot = nullptr) const;
	HTREEITEM ItemFromPath(GtkTreePath* path) const;
	HTREEITEM ItemAt(int x, int y) const;   // widget coordinates

	void SetFontScale(double factor) const;

private:
	GtkTreePath* PathOf(HTREEITEM hti) const;
	void AddToStore(HTREEITEM node, GtkTreeIter* parent);
	void FreeNode(HTREEITEM node);
	void DeleteAllNodes();
};
