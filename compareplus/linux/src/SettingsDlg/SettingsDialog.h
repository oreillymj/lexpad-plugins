/*
 * ComparePlus for Notepad++ for Linux: Settings dialog (GTK). Same settings, limits and Reset
 * defaults as ComparePlus's Win32 dialog (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 * The toolbar section is left out: this port of Notepad++ has no plugin toolbar icons.
 */
#pragma once

#include <windows.h>
#include "UserSettings.h"

class SettingsDialog
{
public:
	SettingsDialog(HINSTANCE, HWND hWnd) : _hParent(hWnd) {}
	UINT doDialog(UserSettings* settings);   // IDOK or IDCANCEL

private:
	HWND _hParent;
};
