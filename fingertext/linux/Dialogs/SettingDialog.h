// FingerText for Notepad++ for Linux: upstream's settings dialog is an unfinished placeholder
// (a "Testing" label behind a developer menu item that is not shown here); settings are edited
// in FingerText.ini (Plugins > FingerText > Settings), as upstream does.
#ifndef SETTING_DLG_H
#define SETTING_DLG_H
#include <windows.h>
#include "PluginInterface.h"

class SettingDlg
{
public:
	void init(HINSTANCE, NppData) {}
	void doDialog() {}
	virtual void destroy() {}
	virtual ~SettingDlg() {}
};
#endif // SETTING_DLG_H
