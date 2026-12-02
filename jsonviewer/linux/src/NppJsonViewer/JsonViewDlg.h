// JSON Viewer for Notepad++ for Linux: the docked JSON panel, as a GTK widget.
// Same public interface as the Win32 JsonViewDlg; the docking is done by the editor through
// NPPM_DMMREGASDCKDLG / NPPM_DMMSHOW / NPPM_DMMHIDE with the panel's GtkWidget as hClient.
#pragma once
#include <string>
#include <memory>
#include <vector>
#include <optional>
#include <gtk/gtk.h>
#include "PluginInterface.h"
#include "TreeViewCtrl.h"
#include "ScintillaEditor.h"
#include "JsonHandler.h"
#include "JsonNode.h"
#include "TreeHandler.h"

class JsonViewDlg : public TreeHandler
{
	enum class eMethod
	{
		FormatJson,
		GetCompressedJson,
		ParseJson,
		ValidateJson,
		SortJsonByKey
	};

public:
	JsonViewDlg(HINSTANCE hInstance, const NppData& nppData, const bool& isReady, int nCmdId, std::shared_ptr<Setting>& pSetting);
	virtual ~JsonViewDlg();

	void ShowDlg(bool bShow);
	bool isCreated() const { return m_pPanel != nullptr; }
	bool isVisible() const { return m_pPanel && gtk_widget_get_visible(m_pPanel); }
	HWND getHSelf() const { return m_pPanel; }
	void Refresh() { DrawJsonTree(); }

	void FormatJson();
	void FormatJsonLines();
	void CompressJson();
	void SortJsonByKey();
	void HandleTabActivated();
	void UpdateTitle();

	HTREEITEM InsertToTree(HTREEITEM parent, const std::string& text) override;
	HTREEITEM InsertToTree(HTREEITEM parent, const std::string& text, const Position& pos) override;
	void AppendNodeCount(HTREEITEM node, unsigned elementCount, bool bArray) override;

private:
	void Create();
	void DrawJsonTree();
	void ReDrawJsonTree(bool bForce = false);
	void HighlightAsJson(bool bForcefully = false) const;
	auto PopulateTreeUsingSax(HTREEITEM tree_root, const std::string& jsonText) -> std::optional<std::wstring>;
	void ValidateJson();
	void UpdateNodePath(HTREEITEM htiNode) const;
	void SetNodePathText(const std::wstring& text) const;
	void GoToLine(size_t nLineToGo) const;
	void GoToPosition(size_t nLineToGo, size_t nPos, size_t nLen) const;
	void SearchInTree();
	auto GetTitleFileName() const -> std::wstring;

	void ShowContextMenu(HTREEITEM htiNode, GdkEvent* ev);
	void ContextMenuExpand(bool bExpand);
	auto CopyName() const -> std::wstring;
	auto CopyKey() const -> std::wstring;
	auto CopyValue() const -> std::wstring;
	auto CopyPath() const -> std::wstring;
	static void CopyToClipboard(const std::wstring& text);

	int ShowMessage(const std::wstring& title, const std::wstring& msg, int flag, bool bDonotShow = false);
	void ReportError(const JsonError& error);
	void ToggleMenuItemState(bool bVisible);
	void EnableControls(bool enable);

	void UpdateUIOnZoom(int zoomPercentage);
	void PersistZoom(int zoomPercentage);

	auto GetFormatSetting() const -> std::tuple<LE, LF, char, unsigned>;
	bool CheckForTokenUndefined(eMethod method, std::string selectedText, Result& res, HTREEITEM tree_root);
	bool IsMultiSelection(const ScintillaData& scintillaData) const;
	auto IsSelectionValidJson(const ScintillaData& scintillaData) const -> std::optional<std::string>;
	void ProcessScintillaData(const ScintillaData& scintillaData, std::string& text, ScintillaCode& code) const;

private:
	int m_nDlgId = -1;
	NppData m_NppData = {};
	const bool& m_IsNppReady;
	bool m_bSelecting = false;   // selection changed by the program, not the user

	GtkWidget* m_pPanel = nullptr;
	GtkWidget* m_pSearch = nullptr;
	GtkWidget* m_pNodePath = nullptr;
	GtkWidget* m_pZoom = nullptr;
	GtkWidget* m_pZoomLabel = nullptr;
	std::vector<GtkWidget*> m_buttons;

	std::unique_ptr<wchar_t[]> m_pCurrFileName;
	std::unique_ptr<ScintillaEditor> m_pEditor = nullptr;
	std::unique_ptr<TreeViewCtrl> m_pTreeView = nullptr;
	std::shared_ptr<Setting> m_pSetting = nullptr;
};
