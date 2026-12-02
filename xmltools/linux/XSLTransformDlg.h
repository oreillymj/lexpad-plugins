// XML Tools for Notepad++ for Linux: XSL transformation window (GTK), same interface as upstream's
// CXSLTransformDlg.
#pragma once
#include "StdAfx.h"
#include <gtk/gtk.h>

class CXSLTransformDlg {
public:
	enum { IDD = 0 };
	CXSLTransformDlg(void* pParent = NULL, unsigned long flags = 0) {}
	BOOL Create(int, void*) { return TRUE; }
	BOOL ShowWindow(int);
	INT_PTR DoModal() { ShowWindow(SW_SHOW); return IDOK; }

private:
	GtkWidget* m_window = nullptr;
	GtkWidget* m_file = nullptr;
	GtkWidget* m_options = nullptr;
	void build();
	void transform();
	void browse();
};
