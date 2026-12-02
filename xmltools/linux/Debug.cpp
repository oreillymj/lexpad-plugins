// XML Tools for Notepad++ for Linux: debug log (Plugins > XML Tools > Debug window...).
// Same API as upstream's Debug.cpp; the lines go to a GTK window instead of an MFC dialog.
#include "StdAfx.h"
#include "Debug.h"
#include "Config.h"
#include "GtkDialogs.h"

void createDebugDlg() {}
void detroyDebugDlg() {}
void showDebugDlg() { gtkdlg::showDebugLog(); }

void dbg(const CStringW line, DBG_LEVEL level)
{
	if (level >= config.dbgLevel) gtkdlg::debugAppend(line.c_str(), false);
}

void dbgln(const char* line, DBG_LEVEL level)
{
	if (level >= config.dbgLevel) gtkdlg::debugAppend(CStringW(line).c_str(), true);
}

void dbgln(const CStringW line, DBG_LEVEL level)
{
	if (level >= config.dbgLevel) gtkdlg::debugAppend(line.c_str(), true);
}

void dbgln(const std::wstring& line, DBG_LEVEL level)
{
	if (level >= config.dbgLevel) gtkdlg::debugAppend(line.c_str(), true);
}

void dbgln(const TCHAR* line, DBG_LEVEL level)
{
	if (level >= config.dbgLevel) gtkdlg::debugAppend(line ? line : L"", true);
}
