// JSON Viewer for Notepad++ for Linux: the docked JSON panel (GTK).
// The JSON logic (format, compress, sort, validate, "undefined" handling, tree search, node paths)
// is JSON Viewer's own (https://github.com/NPP-JSONViewer/JSON-Viewer, MIT licence); only the
// Win32 dialog/control code is replaced by GTK widgets.
#include <algorithm>
#include <format>
#include <regex>
#include "JsonViewDlg.h"
#include "Docking.h"
#include "Define.h"
#include "StringHelper.h"
#include "RapidJsonHandler.h"
#include "ScintillaEditor.h"
#include "Profile.h"

constexpr int FILENAME_LEN_IN_TITLE = 16;
constexpr int ZOOM_MIN = 80, ZOOM_MAX = 250;

namespace {
std::string u8(const std::wstring& w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w.c_str()), static_cast<glong>(w.size()), nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

std::wstring wide(const char* s)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s ? s : "", -1, &n);
	std::wstring r(reinterpret_cast<wchar_t*>(u), static_cast<size_t>(n));
	g_free(u);
	return r;
}

GtkWidget* icon_button(const char* icon, const wchar_t* tip)
{
	GtkWidget* b = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_SMALL_TOOLBAR);
	gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
	gtk_widget_set_tooltip_text(b, u8(tip).c_str());
	return b;
}
}

JsonViewDlg::JsonViewDlg(HINSTANCE, const NppData& nppData, const bool& isReady, int nCmdId, std::shared_ptr<Setting>& pSetting)
    : m_nDlgId(nCmdId)
    , m_NppData(nppData)
    , m_IsNppReady(isReady)
    , m_pCurrFileName(std::make_unique<wchar_t[]>(FILENAME_LEN_IN_TITLE))
    , m_pEditor(std::make_unique<ScintillaEditor>(nppData))
    , m_pTreeView(std::make_unique<TreeViewCtrl>())
    , m_pSetting(pSetting)
{
}

JsonViewDlg::~JsonViewDlg() = default;

void JsonViewDlg::Create()
{
	m_pPanel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	gtk_container_set_border_width(GTK_CONTAINER(m_pPanel), 2);

	// tool row: refresh, validate, format | search
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
	GtkWidget* bRefresh = icon_button("view-refresh-symbolic", TOOLTIP_REFRESH);
	GtkWidget* bValidate = icon_button("emblem-ok-symbolic", TOOLTIP_VALIDATE);
	GtkWidget* bFormat = icon_button("format-justify-left-symbolic", TOOLTIP_FORMAT);
	GtkWidget* bSearch = icon_button("edit-find-symbolic", TOOLTIP_SEARCH);
	m_pSearch = gtk_entry_new();
	gtk_entry_set_placeholder_text(GTK_ENTRY(m_pSearch), "Search");
	gtk_widget_set_tooltip_text(m_pSearch, u8(TOOLTIP_SEARCH).c_str());
	gtk_box_pack_start(GTK_BOX(row), bRefresh, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), bValidate, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), bFormat, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), gtk_separator_new(GTK_ORIENTATION_VERTICAL), FALSE, FALSE, 2);
	gtk_box_pack_start(GTK_BOX(row), m_pSearch, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(row), bSearch, FALSE, FALSE, 0);
	m_buttons = {bRefresh, bValidate, bFormat, bSearch, m_pSearch};
	g_signal_connect(bRefresh, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { static_cast<JsonViewDlg*>(p)->DrawJsonTree(); }), this);
	g_signal_connect(bValidate, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { static_cast<JsonViewDlg*>(p)->ValidateJson(); }), this);
	g_signal_connect(bFormat, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { static_cast<JsonViewDlg*>(p)->FormatJson(); }), this);
	g_signal_connect(bSearch, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { static_cast<JsonViewDlg*>(p)->SearchInTree(); }), this);
	g_signal_connect(m_pSearch, "activate", G_CALLBACK(+[](GtkEntry*, gpointer p) { static_cast<JsonViewDlg*>(p)->SearchInTree(); }), this);

	// zoom row
	GtkWidget* zrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	m_pZoom = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, ZOOM_MIN, ZOOM_MAX, 10);
	gtk_scale_set_draw_value(GTK_SCALE(m_pZoom), FALSE);
	gtk_widget_set_size_request(m_pZoom, 110, -1);
	gtk_widget_set_tooltip_text(m_pZoom, "Tree zoom (Ctrl+mouse wheel)");
	m_pZoomLabel = gtk_label_new("100%");
	gtk_box_pack_start(GTK_BOX(zrow), m_pZoom, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(zrow), m_pZoomLabel, FALSE, FALSE, 0);
	g_signal_connect(m_pZoom, "value-changed", G_CALLBACK(+[](GtkRange* r, gpointer p) {
		auto* self = static_cast<JsonViewDlg*>(p);
		int pos = static_cast<int>(gtk_range_get_value(r));
		self->UpdateUIOnZoom(pos);
		self->PersistZoom(pos);
	}), this);

	GtkWidget* tree = m_pTreeView->Create();
	GtkWidget* view = m_pTreeView->Widget();
	m_pNodePath = gtk_entry_new();
	gtk_editable_set_editable(GTK_EDITABLE(m_pNodePath), FALSE);
	gtk_entry_set_text(GTK_ENTRY(m_pNodePath), u8(JSON_ROOT).c_str());

	gtk_box_pack_start(GTK_BOX(m_pPanel), row, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(m_pPanel), zrow, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(m_pPanel), tree, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(m_pPanel), m_pNodePath, FALSE, FALSE, 0);

	// tree events: select -> go to line, double-click -> select the key, right-click -> menu
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), "changed", G_CALLBACK(+[](GtkTreeSelection*, gpointer p) {
		auto* self = static_cast<JsonViewDlg*>(p);
		if (self->m_bSelecting) return;
		HTREEITEM hItem = self->m_pTreeView->GetSelection();
		if (!hItem) return;
		self->UpdateNodePath(hItem);
		if (auto pPosition = self->m_pTreeView->GetNodePosition(hItem)) self->GoToLine(pPosition->nLine);
	}), this);
	g_signal_connect(view, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath* path, GtkTreeViewColumn*, gpointer p) {
		auto* self = static_cast<JsonViewDlg*>(p);
		HTREEITEM hItem = self->m_pTreeView->ItemFromPath(path);
		if (auto pPosition = self->m_pTreeView->GetNodePosition(hItem))
			self->GoToPosition(pPosition->nLine, pPosition->nColumn, pPosition->nKeyLength);
	}), this);
	g_signal_connect(view, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* e, gpointer p) -> gboolean {
		auto* self = static_cast<JsonViewDlg*>(p);
		if (e->type != GDK_BUTTON_PRESS || e->button != 3) return FALSE;
		HTREEITEM hItem = self->m_pTreeView->ItemAt(static_cast<int>(e->x), static_cast<int>(e->y));
		if (!hItem) return FALSE;
		self->m_bSelecting = true;
		self->m_pTreeView->SelectItem(hItem);
		self->m_bSelecting = false;
		self->UpdateNodePath(hItem);
		self->ShowContextMenu(hItem, reinterpret_cast<GdkEvent*>(e));
		return TRUE;
	}), this);
	gtk_widget_add_events(view, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
	g_signal_connect(view, "scroll-event", G_CALLBACK(+[](GtkWidget*, GdkEventScroll* e, gpointer p) -> gboolean {
		if (!(e->state & GDK_CONTROL_MASK)) return FALSE;
		auto* self = static_cast<JsonViewDlg*>(p);
		double dy = 0;
		if (e->direction == GDK_SCROLL_UP) dy = -1;
		else if (e->direction == GDK_SCROLL_DOWN) dy = 1;
		else if (e->direction == GDK_SCROLL_SMOOTH) gdk_event_get_scroll_deltas(reinterpret_cast<GdkEvent*>(e), nullptr, &dy);
		if (dy == 0) return TRUE;
		int pos = static_cast<int>(gtk_range_get_value(GTK_RANGE(self->m_pZoom))) + (dy < 0 ? 10 : -10);
		gtk_range_set_value(GTK_RANGE(self->m_pZoom), std::clamp(pos, ZOOM_MIN, ZOOM_MAX));
		return TRUE;
	}), this);

	// keep the plugin's menu check mark in step with the panel (WM_SHOWWINDOW on Windows)
	g_signal_connect(m_pPanel, "show", G_CALLBACK(+[](GtkWidget*, gpointer p) { static_cast<JsonViewDlg*>(p)->ToggleMenuItemState(true); }), this);
	g_signal_connect(m_pPanel, "hide", G_CALLBACK(+[](GtkWidget*, gpointer p) { static_cast<JsonViewDlg*>(p)->ToggleMenuItemState(false); }), this);

	gtk_range_set_value(GTK_RANGE(m_pZoom), std::clamp(m_pSetting->nTreeZoom, ZOOM_MIN, ZOOM_MAX));
	UpdateUIOnZoom(std::clamp(m_pSetting->nTreeZoom, ZOOM_MIN, ZOOM_MAX));
}

void JsonViewDlg::ShowDlg(bool bShow)
{
	if (!isCreated()) {
		Create();
		g_object_ref_sink(m_pPanel);
		tTbData data {};
		data.hClient = m_pPanel;
		data.uMask = DWS_DF_CONT_LEFT | DWS_ADDINFO;
		data.pszModuleName = L"NppJsonViewer.so";
		data.pszName = TITLE_JSON_PANEL;
		data.pszAddInfo = m_pCurrFileName.get();
		// the dlgID is the index of the funcItem that shows this panel
		data.dlgID = static_cast<int>(CallBackID::SHOW_DOC_PANEL);
		::SendMessage(m_NppData._nppHandle, NPPM_DMMREGASDCKDLG, 0, reinterpret_cast<LPARAM>(&data));
	}

	if (bShow) {
		// Draw json tree now
		DrawJsonTree();
	}
	::SendMessage(m_NppData._nppHandle, bShow ? NPPM_DMMSHOW : NPPM_DMMHIDE, 0, reinterpret_cast<LPARAM>(m_pPanel));
}

void JsonViewDlg::FormatJson()
{
	UpdateTitle();

	const auto selectedData = m_pEditor->GetJsonText();
	const auto selectedText = IsSelectionValidJson(selectedData);

	if (!selectedText.has_value() || selectedText.value().empty()) {
		const std::wstring msg = IsMultiSelection(selectedData) ? JSON_ERR_MULTI_SELECTION : JSON_ERR_PARSE;
		ShowMessage(JSON_INFO_TITLE, msg, MB_OK | MB_ICONINFORMATION);
		return;
	}

	auto [le, lf, indentChar, indentLen] = GetFormatSetting();

	Result res = JsonHandler(m_pSetting->parseOptions).FormatJson(selectedText.value(), le, lf, indentChar, indentLen);

	if (res) {
		m_pEditor->ReplaceSelection(*res);
		HighlightAsJson();
	} else {
		if (CheckForTokenUndefined(JsonViewDlg::eMethod::FormatJson, selectedText.value(), res, NULL)) return;

		ReportError(res.error());
	}

	ReDrawJsonTree();
}

void JsonViewDlg::FormatJsonLines()
{
	UpdateTitle();
	m_pEditor->RefreshViewHandle();

	const auto selectedData = m_pEditor->GetJsonText();
	const auto selectedText = IsSelectionValidJson(selectedData);
	if (!selectedText.has_value() || selectedText.value().empty()) {
		const std::wstring msg = IsMultiSelection(selectedData) ? JSON_ERR_MULTI_SELECTION : JSON_ERR_PARSE;
		ShowMessage(JSON_INFO_TITLE, msg, MB_OK | MB_ICONINFORMATION);
		return;
	}

	auto [le, lf, indentChar, indentLen] = GetFormatSetting();
	const Result res = JsonHandler(m_pSetting->parseOptions).FormatJsonLines(selectedText.value(), le, lf, indentChar, indentLen);
	if (res) {
		m_pEditor->ReplaceSelection(*res);
		HighlightAsJson();
	} else {
		ReportError(res.error());
	}
	// The tree viewer accepts a single JSON document, not a stream of records: not redrawn here.
}

void JsonViewDlg::CompressJson()
{
	UpdateTitle();

	const auto selectedData = m_pEditor->GetJsonText();
	const auto selectedText = IsSelectionValidJson(selectedData);

	if (!selectedText.has_value() || selectedText.value().empty()) {
		const std::wstring msg = IsMultiSelection(selectedData) ? JSON_ERR_MULTI_SELECTION : JSON_ERR_PARSE;
		ShowMessage(JSON_INFO_TITLE, msg, MB_OK | MB_ICONINFORMATION);
		return;
	}

	Result res = JsonHandler(m_pSetting->parseOptions).GetCompressedJson(selectedText.value());

	if (res) {
		m_pEditor->ReplaceSelection(*res);
		HighlightAsJson();
	} else {
		if (CheckForTokenUndefined(JsonViewDlg::eMethod::GetCompressedJson, selectedText.value(), res, NULL)) return;

		ReportError(res.error());
	}

	ReDrawJsonTree();
}

void JsonViewDlg::SortJsonByKey()
{
	UpdateTitle();

	const auto selectedData = m_pEditor->GetJsonText();
	const auto selectedText = IsSelectionValidJson(selectedData);

	if (!selectedText.has_value() || selectedText.value().empty()) {
		const std::wstring msg = IsMultiSelection(selectedData) ? JSON_ERR_MULTI_SELECTION : JSON_ERR_PARSE;
		ShowMessage(JSON_INFO_TITLE, msg, MB_OK | MB_ICONINFORMATION);
		return;
	}

	auto [le, lf, indentChar, indentLen] = GetFormatSetting();

	Result res = JsonHandler(m_pSetting->parseOptions).SortJsonByKey(selectedText.value(), le, lf, indentChar, indentLen);

	if (res) {
		m_pEditor->ReplaceSelection(*res);
		HighlightAsJson();
	} else {
		if (CheckForTokenUndefined(JsonViewDlg::eMethod::SortJsonByKey, selectedText.value(), res, NULL)) return;

		ReportError(res.error());
	}

	ReDrawJsonTree();
}

bool JsonViewDlg::CheckForTokenUndefined(eMethod method, std::string selectedText, Result& res, HTREEITEM tree_root)
{
	auto [le, lf, indentChar, indentLen] = GetFormatSetting();

	if (m_pSetting->parseOptions.bReplaceUndefined) {
		auto text = selectedText.substr(res.error().position, 9);
		StringHelper::ToLower(text);

		if (text == "undefined") {
			try {
				std::regex regex("([:\\[,])([\\s]*?)undefined([\\s,}]*?)", std::regex_constants::icase);
				text = std::regex_replace(selectedText, regex, "$1$2null");
				switch (method) {
				case eMethod::FormatJson:
					res = JsonHandler(m_pSetting->parseOptions).FormatJson(text, le, lf, indentChar, indentLen);
					break;
				case eMethod::GetCompressedJson:
					res = JsonHandler(m_pSetting->parseOptions).GetCompressedJson(text);
					break;
				case eMethod::ParseJson: {
					RapidJsonHandler handler(this, tree_root);
					rapidjson::StringBuffer sb;
					res = JsonHandler(m_pSetting->parseOptions).ParseJson<flgBaseReader>(text, sb, handler);
					break;
				}
				case eMethod::ValidateJson:
					res = JsonHandler(m_pSetting->parseOptions).ValidateJson(text);
					break;
				case eMethod::SortJsonByKey:
					res = JsonHandler(m_pSetting->parseOptions).SortJsonByKey(text, le, lf, indentChar, indentLen);
					break;
				}
				if (res) {
					bool bShouldReplace = method == eMethod::ParseJson || method == eMethod::ValidateJson || method == eMethod::SortJsonByKey;
					m_pEditor->ReplaceSelection(bShouldReplace ? text : *res);
					HighlightAsJson();
					return true;
				} else {
					m_pEditor->ReplaceSelection(text);
					m_pEditor->MakeSelection(m_pEditor->GetSelectionStart(), text.length());
					m_pEditor->RefreshSelectionPos();
				}
			} catch (const std::exception&) {
			}
		}
	}
	return false;
}

bool JsonViewDlg::IsMultiSelection(const ScintillaData& scintillaData) const
{
	std::string text;
	ScintillaCode code = ScintillaCode::Unknown;
	ProcessScintillaData(scintillaData, text, code);
	return code == ScintillaCode::MultiLineSelection;
}

auto JsonViewDlg::IsSelectionValidJson(const ScintillaData& scintillaData) const -> std::optional<std::string>
{
	std::string text;
	ScintillaCode code = ScintillaCode::Unknown;
	ProcessScintillaData(scintillaData, text, code);
	if (code == ScintillaCode::Success) return text;
	return std::nullopt;
}

void JsonViewDlg::ProcessScintillaData(const ScintillaData& scintillaData, std::string& text, ScintillaCode& code) const
{
	text.clear();
	code = ScintillaCode::Unknown;
	std::visit(
	    [&text, &code](auto&& arg) {
		    using T = std::decay_t<decltype(arg)>;
		    if constexpr (std::is_same_v<T, std::string>) {
			    text = arg;
			    code = ScintillaCode::Success;
		    } else if constexpr (std::is_same_v<T, ScintillaCode>) {
			    code = arg;
		    }
	    },
	    scintillaData);
}

void JsonViewDlg::HandleTabActivated()
{
	const bool bIsVisible = isCreated() && isVisible();
	if (bIsVisible) {
		m_pEditor->RefreshViewHandle();
		if (m_pEditor->IsJsonFile()) {
			if (m_pSetting->bFollowCurrentTab) DrawJsonTree();
			if (m_pSetting->bAutoFormat) FormatJson();
		}
	}
}

void JsonViewDlg::ValidateJson()
{
	UpdateTitle();

	const auto selectedData = m_pEditor->GetJsonText();
	const auto selectedText = IsSelectionValidJson(selectedData);

	if (!selectedText.has_value() || selectedText.value().empty()) {
		const std::wstring msg = IsMultiSelection(selectedData) ? JSON_ERR_MULTI_SELECTION : JSON_ERR_PARSE;
		ShowMessage(JSON_INFO_TITLE, msg, MB_OK | MB_ICONINFORMATION);
		return;
	}

	Result res = JsonHandler(m_pSetting->parseOptions).ValidateJson(selectedText.value());

	if (res) {
		ShowMessage(JSON_INFO_TITLE, JSON_ERR_VALIDATE_SUCCESS, MB_OK | MB_ICONINFORMATION);
	} else {
		if (CheckForTokenUndefined(JsonViewDlg::eMethod::ValidateJson, selectedText.value(), res, NULL)) {
			ShowMessage(JSON_INFO_TITLE, JSON_ERR_VALIDATE_SUCCESS, MB_OK | MB_ICONINFORMATION);
			return;
		}
		ReportError(res.error());
	}

	DrawJsonTree();
}

void JsonViewDlg::DrawJsonTree()
{
	if (!isCreated()) return;
	UpdateTitle();

	EnableControls(false);

	HTREEITEM rootNode = m_pTreeView->InitTree();

	// Refresh the view
	m_pEditor->RefreshViewHandle();
	const auto selectedData = m_pEditor->GetJsonText();
	const auto selectedText = IsSelectionValidJson(selectedData);

	std::optional<std::wstring> error;
	if (!selectedText.has_value() || selectedText.value().empty()) {
		m_pTreeView->InsertNode(JSON_ERR_PARSE, 0, rootNode);
		if (IsMultiSelection(selectedData)) ShowMessage(JSON_INFO_TITLE, JSON_ERR_MULTI_SELECTION, MB_OK | MB_ICONINFORMATION);
	} else {
		auto res = PopulateTreeUsingSax(rootNode, selectedText.value());
		if (res.has_value()) {
			// When Notepad++ starts with the panel open on what may be a plain text file, don't pop up
			// an error: just mark the tree. A real JSON file with an error has more than one node.
			if (!m_IsNppReady && m_pTreeView->GetNodeCount() <= 1)
				m_pTreeView->InsertNode(JSON_ERR_VALIDATE, 0, rootNode);
			else
				error = res;
		}
	}

	m_pTreeView->Sync();
	m_pTreeView->Expand(rootNode);
	EnableControls(true);
	if (error) ShowMessage(JSON_ERROR_TITLE, error.value(), MB_OK | MB_ICONERROR);
}

void JsonViewDlg::ReDrawJsonTree(bool bForce)
{
	const bool bIsVisible = isCreated() && isVisible();
	if (bForce || bIsVisible) DrawJsonTree();
}

void JsonViewDlg::HighlightAsJson(bool bForcefully) const
{
	if (bForcefully || m_pSetting->bUseJsonHighlight) m_pEditor->SetLangAsJson();
}

auto JsonViewDlg::PopulateTreeUsingSax(HTREEITEM tree_root, const std::string& jsonText) -> std::optional<std::wstring>
{
	std::optional<std::wstring> retVal = std::nullopt;

	auto pTS = std::make_shared<TrackingStream>(jsonText);
	RapidJsonHandler handler(this, tree_root, pTS);
	rapidjson::StringBuffer sb;

	Result res = JsonHandler(m_pSetting->parseOptions).ParseJson<flgBaseReader>(jsonText, sb, handler, pTS);
	if (!res) {
		if (CheckForTokenUndefined(JsonViewDlg::eMethod::ParseJson, jsonText, res, tree_root)) return retVal;

		if (jsonText.empty()) {
			retVal = std::make_optional<std::wstring>(JSON_ERR_PARSE);
		} else {
			// Mark the error position
			size_t start = m_pEditor->GetSelectionStart();
			size_t errPosition = start + static_cast<size_t>(res.error().position);
			m_pEditor->MakeSelection(errPosition, errPosition + 1);

			std::string err = std::format("\n\nError: ({} : {})", res.error().code, res.error().message);
			retVal = std::make_optional<std::wstring>((JSON_ERR_VALIDATE + StringHelper::ToWstring(err)));
		}
	} else {
		HighlightAsJson();
	}
	return retVal;
}

HTREEITEM JsonViewDlg::InsertToTree(HTREEITEM parent, const std::string& text)
{
	return m_pTreeView->InsertNode(StringHelper::ToWstring(text, CP_UTF8), 0, parent);
}

HTREEITEM JsonViewDlg::InsertToTree(HTREEITEM parent, const std::string& text, const Position& pos)
{
	auto lparam = new Position(pos);
	return m_pTreeView->InsertNode(StringHelper::ToWstring(text, CP_UTF8), reinterpret_cast<LPARAM>(lparam), parent);
}

void JsonViewDlg::AppendNodeCount(HTREEITEM node, unsigned elementCount, bool bArray)
{
	if (!node) return;
	auto txt = m_pTreeView->GetNodeName(node, false);
	txt += L" ";
	txt += bArray ? L"[" : L"{";
	txt += std::to_wstring(elementCount);
	txt += bArray ? L"]" : L"}";
	m_pTreeView->UpdateNodeText(node, txt);
}

void JsonViewDlg::SetNodePathText(const std::wstring& text) const
{
	gtk_entry_set_text(GTK_ENTRY(m_pNodePath), u8(text).c_str());
}

void JsonViewDlg::UpdateNodePath(HTREEITEM htiNode) const
{
	SetNodePathText(m_pTreeView->GetNodePath(htiNode));
}

void JsonViewDlg::GoToLine(size_t nLineToGo) const
{
	m_pEditor->GoToLine(nLineToGo);
}

void JsonViewDlg::GoToPosition(size_t nLineToGo, size_t nPos, size_t nLen) const
{
	m_pEditor->GoToPosition(nLineToGo, nPos, nLen);
}

void JsonViewDlg::SearchInTree()
{
	std::wstring itemToSearch = wide(gtk_entry_get_text(GTK_ENTRY(m_pSearch)));
	SetNodePathText(STR_SRCH_SEARCHING + itemToSearch);
	m_bSelecting = true;
	m_pTreeView->SetSelection(nullptr);
	m_bSelecting = false;

	static int foundCount = 0;
	static std::wstring previousSearch;
	static HTREEITEM nextNode = nullptr;
	static HTREEITEM searchRoot = nullptr;

	// New search (or a redrawn tree), hence search from beginning
	if (previousSearch != itemToSearch || searchRoot != m_pTreeView->GetRoot()) {
		previousSearch = itemToSearch;
		searchRoot = m_pTreeView->GetRoot();
		nextNode = m_pTreeView->NextItem(m_pTreeView->GetRoot());
		foundCount = 0;
	} else {
		nextNode = nextNode ? m_pTreeView->NextItem(nextNode) : nullptr;
		if (!nextNode || nextNode == m_pTreeView->GetRoot()) {
			nextNode = m_pTreeView->NextItem(m_pTreeView->GetRoot());
			foundCount = 0;
		}
	}

	// Check if this is an empty json
	std::wstring nodeText = m_pTreeView->GetNodeName(nextNode, true);
	if (nodeText.empty() || nodeText == JSON_ERR_PARSE) {
		SetNodePathText(STR_SRCH_NOTFOUND + itemToSearch);
		return;
	}

	bool bFound = false;
	while (!bFound && nextNode) {
		nodeText = m_pTreeView->GetNodeName(nextNode, true);
		auto nodeKey = m_pTreeView->GetNodeKey(nextNode);
		auto nodeVal = m_pTreeView->GetNodeValue(nextNode);

		// Search in node value
		//  1. If both key and value are not equal
		//  2. If both are equal, but not all three (key, value and keyValue)
		//  3. If all three equal, but key does not start with '[' and end with ']'
		bool shouldSearch = (nodeKey != nodeVal);
		shouldSearch |= (nodeKey == nodeVal && nodeKey != nodeText);
		shouldSearch |= (nodeKey == nodeVal && nodeKey == nodeText && !nodeKey.starts_with(L"[") && !nodeKey.ends_with(L"]"));
		if (shouldSearch) bFound = StringHelper::Contains(nodeVal, itemToSearch);

		// Search in Key if not found in value, unless the key is an array index "[n]"
		shouldSearch = (!nodeKey.starts_with(L"[") && !nodeKey.ends_with(L"]"));
		if (!bFound && shouldSearch) bFound = StringHelper::Contains(nodeKey, itemToSearch);

		if (bFound) break;
		nextNode = m_pTreeView->NextItem(nextNode);
	}

	if (bFound) {
		UpdateNodePath(nextNode);
		m_bSelecting = true;
		m_pTreeView->SetSelection(nextNode);
		m_bSelecting = false;
		++foundCount;
	} else {
		SetNodePathText((foundCount ? STR_SRCH_NOMOREFOUND : STR_SRCH_NOTFOUND) + itemToSearch);
	}
}

void JsonViewDlg::UpdateTitle()
{
	const auto titleFileName = GetTitleFileName();
	if (!titleFileName.empty()) {
		if (!m_pCurrFileName) m_pCurrFileName = std::make_unique<wchar_t[]>(FILENAME_LEN_IN_TITLE);

		if (_wcsicmp(m_pCurrFileName.get(), titleFileName.c_str()) != 0) {
			wmemset(m_pCurrFileName.get(), 0, FILENAME_LEN_IN_TITLE);
			wcsncpy_s(m_pCurrFileName.get(), FILENAME_LEN_IN_TITLE, titleFileName.c_str(), _TRUNCATE);
			if (isCreated()) ::SendMessage(m_NppData._nppHandle, NPPM_DMMUPDATEDISPINFO, 0, reinterpret_cast<LPARAM>(m_pPanel));
		}
	}
}

auto JsonViewDlg::GetTitleFileName() const -> std::wstring
{
	auto currFile = m_pEditor->GetCurrentFileName();
	if (currFile.length() >= FILENAME_LEN_IN_TITLE) {
		// If the filename is too long, truncate it and add "..."
		currFile = currFile.substr(0, FILENAME_LEN_IN_TITLE - 4) + L"...";
	}
	return currFile;
}

void JsonViewDlg::ShowContextMenu(HTREEITEM htiNode, GdkEvent* ev)
{
	bool bEnableCopyName = true;
	bool bEnableCopyValue = true;
	bool bEnableCopyPath = true;
	bool bEnableExpand = false;
	bool bEnableCollapse = false;

	if (m_pTreeView->GetRoot() == htiNode) {
		bEnableCopyName = false;
		bEnableCopyValue = false;
		bEnableCopyPath = false;
	}
	if (m_pTreeView->HasChild(htiNode)) {
		bEnableCopyName = false;
		bEnableCopyValue = false;
		bEnableCollapse = m_pTreeView->IsThisOrAnyChildExpanded(htiNode);
		bEnableExpand = m_pTreeView->IsThisOrAnyChildCollapsed(htiNode);
	}

	GtkWidget* menu = gtk_menu_new();
	auto add = [&](const wchar_t* label, bool enabled, void (*cb)(JsonViewDlg*)) {
		GtkWidget* it = gtk_menu_item_new_with_label(u8(label).c_str());
		gtk_widget_set_sensitive(it, enabled);
		g_object_set_data(G_OBJECT(it), "cb", reinterpret_cast<gpointer>(cb));
		g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem* mi, gpointer p) {
			auto f = reinterpret_cast<void (*)(JsonViewDlg*)>(g_object_get_data(G_OBJECT(mi), "cb"));
			f(static_cast<JsonViewDlg*>(p));
		}), this);
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
	};
	add(STR_COPY, true, [](JsonViewDlg* d) { CopyToClipboard(d->CopyName()); });
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
	add(STR_COPYNAME, bEnableCopyName, [](JsonViewDlg* d) { CopyToClipboard(d->CopyKey()); });
	add(STR_COPYVALUE, bEnableCopyValue, [](JsonViewDlg* d) { CopyToClipboard(d->CopyValue()); });
	add(STR_COPYPATH, bEnableCopyPath, [](JsonViewDlg* d) { CopyToClipboard(d->CopyPath()); });
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
	add(STR_EXPANDALL, bEnableExpand, [](JsonViewDlg* d) { d->ContextMenuExpand(true); });
	add(STR_COLLAPSEALL, bEnableCollapse, [](JsonViewDlg* d) { d->ContextMenuExpand(false); });
	gtk_widget_show_all(menu);
	g_signal_connect(menu, "deactivate", G_CALLBACK(+[](GtkMenuShell* m, gpointer) {
		g_idle_add([](gpointer w) -> gboolean { gtk_widget_destroy(GTK_WIDGET(w)); return G_SOURCE_REMOVE; }, m);
	}), nullptr);
	gtk_menu_popup_at_pointer(GTK_MENU(menu), ev);
}

void JsonViewDlg::ContextMenuExpand(bool bExpand)
{
	HTREEITEM htiSelected = m_pTreeView->GetSelection();
	if (htiSelected == nullptr) return;
	if (bExpand) {
		m_pTreeView->ExpandAll(htiSelected);
		return;
	}
	HTREEITEM htiRoot = m_pTreeView->GetRoot();
	HTREEITEM htiNext = htiSelected;
	while (htiNext != nullptr) {
		if (htiNext != htiRoot) m_pTreeView->Collapse(htiNext);
		htiNext = m_pTreeView->NextItem(htiNext, htiSelected);
	}
}

auto JsonViewDlg::CopyName() const -> std::wstring
{
	HTREEITEM n = m_pTreeView->GetSelection();
	return n ? m_pTreeView->GetNodeName(n, true) : std::wstring();
}

auto JsonViewDlg::CopyKey() const -> std::wstring
{
	HTREEITEM n = m_pTreeView->GetSelection();
	return n ? m_pTreeView->GetNodeKey(n) : std::wstring();
}

auto JsonViewDlg::CopyValue() const -> std::wstring
{
	HTREEITEM n = m_pTreeView->GetSelection();
	return n ? m_pTreeView->GetNodeValue(n) : std::wstring();
}

auto JsonViewDlg::CopyPath() const -> std::wstring
{
	HTREEITEM n = m_pTreeView->GetSelection();
	return n ? m_pTreeView->GetNodePath(n) : std::wstring();
}

void JsonViewDlg::CopyToClipboard(const std::wstring& text)
{
	gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), u8(text).c_str(), -1);
}

int JsonViewDlg::ShowMessage(const std::wstring& title, const std::wstring& msg, int flag, bool bDonotShow)
{
	return !bDonotShow ? ::MessageBox(m_NppData._nppHandle, msg.c_str(), title.c_str(), flag) : IDOK;
}

void JsonViewDlg::ReportError(const JsonError& error)
{
	// Mark the error position
	size_t start = m_pEditor->GetSelectionStart() + error.position;
	size_t end = m_pEditor->GetSelectionEnd();
	m_pEditor->MakeSelection(start, end);

	std::string err = std::format("\n\nError: ({} : {})", error.code, error.message);
	ShowMessage(JSON_ERROR_TITLE, (JSON_ERR_VALIDATE + StringHelper::ToWstring(err)), MB_OK | MB_ICONERROR);
}

void JsonViewDlg::ToggleMenuItemState(bool bVisible)
{
	::SendMessage(m_NppData._nppHandle, NPPM_SETMENUITEMCHECK, static_cast<WPARAM>(m_nDlgId), bVisible);
}

void JsonViewDlg::EnableControls(bool enable)
{
	for (GtkWidget* w : m_buttons) gtk_widget_set_sensitive(w, enable);
}

void JsonViewDlg::UpdateUIOnZoom(int zoomPercentage)
{
	gchar* t = g_strdup_printf("%d%%", zoomPercentage);
	gtk_label_set_text(GTK_LABEL(m_pZoomLabel), t);
	g_free(t);
	m_pTreeView->SetFontScale(zoomPercentage / 100.0);
}

void JsonViewDlg::PersistZoom(int zoomPercentage)
{
	if (zoomPercentage < ZOOM_MIN || zoomPercentage > ZOOM_MAX) return;
	m_pSetting->nTreeZoom = zoomPercentage;
}

auto JsonViewDlg::GetFormatSetting() const -> std::tuple<LE, LF, char, unsigned>
{
	LE le = LE::kCrLf;
	LF lf = static_cast<LF>(m_pSetting->lineFormat);
	char indentChar = ' ';
	unsigned indentLen = 0;

	switch (m_pSetting->lineEnding) {
	case LineEnding::WINDOWS: le = LE::kCrLf; break;
	case LineEnding::UNIX: le = LE::kLf; break;
	case LineEnding::MAC: le = LE::kCr; break;
	case LineEnding::AUTO:
	default:   // takes from Notepad++
		switch (m_pEditor->GetEOL()) {
		case 0: le = LE::kCrLf; break;
		case 1: le = LE::kCr; break;
		default: le = LE::kLf; break;
		}
	}

	switch (m_pSetting->indent.style) {
	case IndentStyle::TAB:
		indentChar = '\t';
		indentLen = 1;
		break;
	case IndentStyle::SPACE:
		indentChar = ' ';
		indentLen = m_pSetting->indent.len;
		break;
	case IndentStyle::AUTO:
	default: {   // takes from Notepad++
		auto [c, l] = m_pEditor->GetIndent();
		indentChar = c;
		indentLen = l;
		break;
	}
	}
	return {le, lf, indentChar, indentLen};
}
