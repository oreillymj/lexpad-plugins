/*
 * ComparePlus for Notepad++ for Linux: About dialog (GTK), same contents as ComparePlus's
 * Win32 dialog (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#pragma once

#include <windows.h>
#include <string>

class AboutDialog
{
public:
	AboutDialog(HINSTANCE, HWND hWnd, const std::wstring& libGit2Ver, const std::wstring& sqlite3Ver) :
		_hParent(hWnd), _libGit2Ver(libGit2Ver), _sqlite3Ver(sqlite3Ver) {}
	UINT doDialog();

private:
	HWND _hParent;
	std::wstring _libGit2Ver;
	std::wstring _sqlite3Ver;
};
