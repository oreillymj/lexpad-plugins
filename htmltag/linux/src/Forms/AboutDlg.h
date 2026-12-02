/*
  HTML Tag for Notepad++ for Linux: replaces upstream's Win32 About dialog with a GTK one
  (same interface as upstream's AboutDlg).
  This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
*/
#ifndef ABOUT_DLG_H
#define ABOUT_DLG_H

#include "LocalizedPlugin.h"

class AboutDlg final {
public:
	explicit AboutDlg(HINSTANCE, NppData const &data) : _data(data) {}
	void show();

private:
	NppData _data;
};
#endif // ~ABOUT_DLG_H
