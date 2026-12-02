// FingerText for Notepad++ for Linux: the snippet insertion dialog, a GTK window with the
// interface of upstream's Win32 InsertionDlg (linux/ft_dialogs.cpp).
#ifndef INSERTION_DLG_H
#define INSERTION_DLG_H
#include <windows.h>
#include "PluginInterface.h"
#include "Dialog.h"

struct FtInsertionWidgets;

class InsertionDlg
{
public:
	InsertionDlg() {}
	void init(HINSTANCE hInst, NppData nppData) { _nppData = nppData; }
	void doDialog(int initialState = 1);
	bool isCreated() const { return _w != nullptr; }
	bool isVisible() const;
	void display(bool toShow = true);
	TCHAR* getEditText();
	void addDockItem(wchar_t* dockItem);
	void clearList();
	bool insertSnippet();
	void clearText();
	void setTextTarget(bool fromTab);
	void setListTarget();
	bool completeSnippets();
	int getEditPos();
	void getSelectText(TCHAR*& buffer, int index = -1);
	void setDlgText(int dlg, TCHAR* showText);
	void changeMode(bool withComment) {}
	void changeExpand();
	void updateInsertionHint();
	void adjustTextHintPosition() {}
	virtual void destroy() {}
	virtual ~InsertionDlg() {}

private:
	void create();
	NppData _nppData{};
	FtInsertionWidgets* _w = nullptr;
};
#endif // INSERTION_DLG_H
