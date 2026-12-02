/*
 * ComparePlus for Notepad++ for Linux: Diffs Visual Filters dialog (GTK), same behaviour as
 * ComparePlus's Win32 dialog (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#pragma once

#include <windows.h>
#include "UserSettings.h"

class VisualFiltersDialog
{
public:
	VisualFiltersDialog(HINSTANCE, HWND hWnd) : _hParent(hWnd) {}
	UINT doDialog(UserSettings* settings);   // IDOK or IDCANCEL

private:
	HWND _hParent;
};
