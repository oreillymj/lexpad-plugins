// JSON Viewer for Notepad++ for Linux: About box (GTK).
#pragma once
#include "Define.h"

class AboutDlg
{
public:
	AboutDlg(HINSTANCE hInstance, HWND hParent, int nCmdId);
	~AboutDlg() = default;
	bool ShowDlg(bool bShow);   // modal; returns false once closed

private:
	HWND m_hParent = nullptr;
};
