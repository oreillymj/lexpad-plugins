// FingerText for Notepad++ for Linux: upstream's creation dialog is an unfinished placeholder
// (a "Static" label behind a developer menu item that is not shown here); snippets are created
// with the SnippetDock's buttons and the snippet editor, as upstream does.
#ifndef CREATION_DLG_H
#define CREATION_DLG_H
#include <windows.h>
#include "PluginInterface.h"

class CreationDlg
{
public:
	void init(HINSTANCE, NppData) {}
	void doDialog() {}
	virtual void destroy() {}
	virtual ~CreationDlg() {}
};
#endif // CREATION_DLG_H
