// XML Tools for Notepad++ for Linux: error list window (GTK), same interface as upstream's CMessageDlg.
#pragma once
#include "StdAfx.h"

class CMessageDlg {
public:
	enum { IDD = 0 };
	CMessageDlg() {}
	CStringW m_sMessage;
	BOOL Create(int, void*) { return TRUE; }
	BOOL ShowWindow(int);   // shows the text in a window; the object deletes itself when it is closed
	INT_PTR DoModal();
};
