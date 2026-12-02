// TextFX2 for Notepad++ for Linux: the plugin's PluginInterface.h macros (NPPTEXT, NPPCHAR,
// PFUNCPLUGINCMD...) on top of the SDK's Notepad++/Scintilla headers.
#ifndef PLUGININTERFACE_H
#define PLUGININTERFACE_H

#ifdef NPP_UNICODE
#define NPPTEXT(quote)	L##quote
#define NPPCHAR			wchar_t
#else
#define NPPTEXT(quote)	quote
#define NPPCHAR			char
#endif

#include <windows.h>
#include <Scintilla.h>
#include <Notepad_plus_msgs.h>

const int nbChar = 64;

struct NppData {
	HWND _nppHandle;
	HWND _scintillaMainHandle;
	HWND _scintillaSecondHandle;
};

#define QSORT_FCMP
typedef void (*PBENOTIFIED)(SCNotification *);
typedef LRESULT (*PMESSAGEPROC)(UINT Message, WPARAM wParam, LPARAM lParam);

struct ShortcutKey {
	bool _isCtrl;
	bool _isAlt;
	bool _isShift;
	UCHAR _key;
};

#define PFUNCPLUGINCMD void
typedef void (PFUNCPLUGINCMD_MSC)(void);

struct FuncItem {
	NPPCHAR _itemName[nbChar];
	PFUNCPLUGINCMD_MSC *_pFunc;
	int _cmdID;
	bool _init2Check;
	ShortcutKey *_pShKey;
};

extern "C" __declspec(dllexport) void setInfo(NppData);
extern "C" __declspec(dllexport) const NPPCHAR * getName();
extern "C" __declspec(dllexport) FuncItem * getFuncsArray(int *);
extern "C" __declspec(dllexport) void beNotified(SCNotification *);
extern "C" __declspec(dllexport) LRESULT messageProc(UINT Message, WPARAM wParam, LPARAM lParam);
extern "C" __declspec(dllexport) BOOL isUnicode();

#endif
