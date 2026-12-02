// JSON Viewer for Notepad++ for Linux: settings dialog (GTK), same options as the Win32 one.
#pragma once
#include <string>
#include <memory>
#include "Define.h"

class SettingsDlg
{
public:
	SettingsDlg(HINSTANCE hInstance, HWND hParent, int nCmdId, const std::wstring& configPath, std::shared_ptr<Setting>& pSetting);
	~SettingsDlg() = default;
	// Runs the dialog modally; returns false once it is closed (no menu check mark stays set).
	bool ShowDlg(bool bShow);

private:
	HWND m_hParent = nullptr;
	std::wstring m_configPath;
	std::shared_ptr<Setting> m_pSetting;
};
