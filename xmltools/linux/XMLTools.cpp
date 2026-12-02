// XML Tools for Notepad++ for Linux: plugin entry points and Notepad++ event handling.
// Event handling, configuration and menu set-up as in upstream's XMLTools.cpp (by Nicolas Crittin,
// GPL-3.0-or-later); without the MFC application object, COM initialisation, toolbar icons and
// the Windows keyboard hook (Escape to clear errors).
#include "StdAfx.h"
#include "Config.h"
#include "XMLTools.h"
#include "nppHelpers.h"
#include "Report.h"
#include "GtkDialogs.h"
#include <libxml/parser.h>
#include <libxslt/xslt.h>
#include <libexslt/exslt.h>
#include <npp_linux.h>

const wchar_t PLUGIN_NAME[] = L"XML Tools";

extern std::vector<FuncItem> nppMenu;

NppData nppData;

void initMenu();
void destroyMenu();

bool hasCurrentDocAnnotations();
void autoXMLCheck();
void autoValidation();
void closeXMLTag();
LangType setAutoXMLType(bool force = FALSE);
void clearBufferAnnnotation();
void deleteAnnotations();

namespace {
bool g_initialized = false;

// Menu entries are built when the plugin is loaded (getFuncsArray), before setInfo on Windows too;
// the configuration has to be read first so the check marks are right.
void ensureMenu()
{
	if (!nppMenu.empty()) return;
	initMenu();
}

// The editor's own "html/xml close tag" (Preferences > Auto-Completion) does what "Tag auto-close"
// does: while it is on, the plugin's option is greyed out and not used, so tags aren't closed twice.
bool hostClosesTags()
{
	return ::SendMessage(nppData._nppHandle, NPPM_LINUX_GETOPTION, NPPL_OPT_AUTOCLOSETAG, 0) != 0;
}

void syncCloseTagItem()
{
	::SendMessage(nppData._nppHandle, NPPM_LINUX_ENABLEMENUITEM, nppMenu[menuitems.menuitemToggleCloseTag]._cmdID, !hostClosesTags());
}
}

void initializePlugin()
{
	if (g_initialized) return;
	g_initialized = true;

	dbgln("initializePlugin()");

	wchar_t pluginConfigPath[MAX_PATH] = { 0 };
	::SendMessage(nppData._nppHandle, NPPM_GETPLUGINSCONFIGDIR, MAX_PATH, (LPARAM)pluginConfigPath);
	dbg("Plugin config dir: "); dbgln(pluginConfigPath);

	dbgln("Reading configuration... ", DBG_LEVEL::DBG_INFO);
	config.Read(pluginConfigPath);

	ensureMenu();

	xmlInitParser();
	exsltRegisterAll();

	dbgln("Initialization finished.", DBG_LEVEL::DBG_INFO);
}

void savePluginParams()
{
	dbgln("savePluginParams()");
	config.Write();
}

extern "C" __declspec(dllexport) void setInfo(NppData notpadPlusData)
{
	nppData = notpadPlusData;
	initializePlugin();
}

extern "C" __declspec(dllexport) const TCHAR* getName()
{
	return PLUGIN_NAME;
}

extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* nbF)
{
	ensureMenu();
	*nbF = static_cast<int>(nppMenu.size());
	return &nppMenu[0];
}

extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM)
{
	return TRUE;
}

extern "C" __declspec(dllexport) void beNotified(SCNotification* notifyCode)
{
	switch (notifyCode->nmhdr.code) {
		case NPPN_READY:
		case NPPN_LINUX_PREFSCHANGED:
			syncCloseTagItem();
			break;
		case NPPN_FILEBEFORESAVE: {
			dbgln("NPP Event: NPPN_FILEBEFORESAVE");
			LangType docType;
			::SendMessage(nppData._nppHandle, NPPM_GETCURRENTLANGTYPE, 0, (LPARAM)&docType);
			if (docType == LangType::L_XML) {
				// XSD validation also checks the syntax, so the syntax check only runs on its own
				// when validation is off
				if (config.doValidation) autoValidation();
				else if (config.doCheckXML) autoXMLCheck();
			}
			break;
		}
		case SCN_CHARADDED: {
			LangType docType = setAutoXMLType();
			if (docType == LangType::L_XML) {
				// closeXMLTag has to run before anything else
				if (config.doCloseTag && notifyCode->ch == '>' && !hostClosesTags()) closeXMLTag();
			}
			break;
		}
		case SCN_MODIFIED: {
			if ((notifyCode->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) && hasCurrentDocAnnotations()) {
				clearErrors();
			}
			break;
		}
		case SCN_UPDATEUI: {
			if (xmltoolsoptions.xpathOnStatusbar) {
				LangType docType = setAutoXMLType();
				if (docType == LangType::L_XML) printCurrentXPathInStatusbar();
			}
			break;
		}
		case NPPN_BUFFERACTIVATED: {
			dbgln("NPP Event: NPPN_BUFFERACTIVATED");
			setAutoXMLType();
			break;
		}
		case NPPN_FILEBEFORECLOSE: {
			clearBufferAnnnotation();
			break;
		}
		case NPPN_SHUTDOWN: {
			deleteAnnotations();
			savePluginParams();
			xsltCleanupGlobals();
			xmlCleanupParser();
			break;
		}
		default:
			break;
	}
}

extern "C" __declspec(dllexport) BOOL isUnicode()
{
	return TRUE;
}

void optionsDlg()
{
	dbgln("optionsDlg()");
	if (gtkdlg::showOptions()) savePluginParams();
}

void aboutBox()
{
	dbgln("aboutBox()");
	gtkdlg::showAbout();
}
