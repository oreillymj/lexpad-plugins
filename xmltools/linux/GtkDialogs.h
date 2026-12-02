// XML Tools for Notepad++ for Linux: GTK dialogs that are not tied to an upstream class.
#pragma once

namespace gtkdlg {
bool showOptions();                                   // true when OK was pressed (options changed)
void showAbout();
void showDebugLog();
void debugAppend(const wchar_t* text, bool newline);
}
