/*
 * ComparePlus for Notepad++ for Linux: "Git Diff since Commit" dialog (GTK), same behaviour as
 * ComparePlus's Win32 dialog (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#pragma once

#include <windows.h>
#include <string>

class GitCommitDialog
{
public:
	GitCommitDialog(HINSTANCE, HWND hWnd) : _hParent(hWnd) {}
	UINT doDialog(std::string& commit);   // IDOK (commit filled in, UTF-8) or IDCANCEL

private:
	HWND _hParent;
};
