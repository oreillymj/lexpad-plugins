// FingerText for Notepad++ for Linux: the SnippetDock, a GTK panel with the interface of
// upstream's Win32 DockingDlg (linux/ft_dialogs.cpp).
#ifndef SNIPPET_DOCK_H
#define SNIPPET_DOCK_H
#include <windows.h>
#include "Docking.h"
#include "Dialog.h"

struct FtDockWidgets;

class DockingDlg
{
public:
	DockingDlg() {}
	void init(HINSTANCE hInst, HWND parent) { _hInst = hInst; _hParent = parent; }
	void create(tTbData* data);
	bool isCreated() const { return _w != nullptr; }
	bool isVisible() const;
	const wchar_t* getPluginFileName() const { return L"FingerText.so"; }
	virtual void display(bool toShow = true);
	void setParent(HWND parent2set) { _hParent = parent2set; }
	void addDockItem(wchar_t* dockItem);
	void resizeListBox(int height = -1, int width = -1) {}
	void clearDock();
	void setDlgText(int dlg, TCHAR* showText);
	void toggleSave(bool buttonOn);
	int getSelection();
	void setupHotspotCombo() {}
	void switchInsertMode(int insert = 1);
	void updateSnippetCount(wchar_t* count);
	void insertHotspot();
	void switchDock(bool toNormal = true);
	void selectSnippetList(int selection);
	int searchSnippetList(wchar_t* key);
	int getTopIndex();
	void setTopIndex(int index);
	void getSelectText(TCHAR*& buffer, int index = -1);
	virtual ~DockingDlg() {}

private:
	HINSTANCE _hInst = nullptr;
	HWND _hParent = nullptr;
	FtDockWidgets* _w = nullptr;
};
#endif // SNIPPET_DOCK_H
