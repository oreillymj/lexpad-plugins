// Force-included (-include) into every ComparePlus source on Linux.
#pragma once
#include <memory>
#include <windows.h>
#include <Notepad_plus_msgs.h>
#include <menuCmdID.h>

// Notepad++'s dark-mode colour block (NPPM_GETDARKMODECOLORS); the editor reports dark mode off.
namespace NppDarkMode {
	struct Colors {
		COLORREF background = 0, softerBackground = 0, hotBackground = 0, pureBackground = 0, errorBackground = 0,
			text = 0, darkerText = 0, disabledText = 0, linkText = 0, edge = 0, hotEdge = 0, disabledEdge = 0;
	};
}

// Newer Notepad++ headers renamed this command
#ifndef IDM_EDIT_SETREADONLY
#define IDM_EDIT_SETREADONLY IDM_EDIT_TOGGLEREADONLY
#endif

// Full path of the newest system copy of a shared library (e.g. L"libgit2.so"), or empty.
#include <string>
std::wstring findSystemLibrary(const char* baseName);
