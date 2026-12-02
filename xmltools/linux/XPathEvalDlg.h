// XML Tools for Notepad++ for Linux: XPath expression evaluation window (GTK), same interface as
// upstream's CXPathEvalDlg (it stays open, so expressions can be re-evaluated while editing).
#pragma once
#include "StdAfx.h"
#include <gtk/gtk.h>

class CXPathEvalDlg {
public:
	enum { IDD = 0 };
	CXPathEvalDlg(void* pParent = NULL, unsigned long flags = 0) {}
	INT_PTR DoModal();
	BOOL Create(int, void*) { return TRUE; }
	BOOL ShowWindow(int) { DoModal(); return TRUE; }

private:
	GtkWidget* m_window = nullptr;
	GtkWidget* m_expr = nullptr;
	GtkWidget* m_ns = nullptr;
	GtkListStore* m_store = nullptr;
	std::wstring m_sResult;
	void build();
	void evaluate();
	void addRow(const std::wstring& type, const std::wstring& name, const std::wstring& value);
	void copyToClipboard();
	void clearList();
};
