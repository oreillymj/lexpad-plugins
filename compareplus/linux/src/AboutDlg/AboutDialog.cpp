/*
 * ComparePlus for Notepad++ for Linux: About dialog (GTK).
 * Contents as in ComparePlus's Win32 AboutDialog (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#include "AboutDialog.h"
#include "GtkDlg.h"
#include "resource.h"

using namespace gtkdlg;

#ifndef TO_STR
#define TO_STR2(x) #x
#define TO_STR(x) TO_STR2(x)
#endif

namespace {
GtkWidget* centred(GtkWidget* box, const std::string& markup)
{
	GtkWidget* l = gtk_label_new(nullptr);
	gtk_label_set_markup(GTK_LABEL(l), markup.c_str());
	gtk_label_set_justify(GTK_LABEL(l), GTK_JUSTIFY_CENTER);
	gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
	return l;
}

std::string esc(const std::string& s)
{
	gchar* e = g_markup_escape_text(s.c_str(), -1);
	std::string r = e;
	g_free(e);
	return r;
}
}

UINT AboutDialog::doDialog()
{
	GtkWidget* dlg = dialog(_hParent, "ComparePlus");
	gtk_dialog_add_buttons(GTK_DIALOG(dlg), "Donate...", 1, "_Close", GTK_RESPONSE_CLOSE, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE);
	GtkWidget* c = content(dlg);

	GtkWidget* f = frame(c, "Info");
	centred(f, "<b>Version " TO_STR(PLUGIN_VERSION) "</b>");
	centred(f, "Build time: " __DATE__);
	centred(f, "Author:  Pavel Nedev");
	centred(f, "ComparePlus is based on Compare plugin by\nTy Landercasper and Jean-S\xC3\xA9" "bastien Leroy");
	centred(f, "Linux port for Notepad++ for Linux");

	f = frame(c, "External libraries");
	centred(f, esc("LibGit2: " + (_libGit2Ver.empty() ? std::string("N/A") : u8(_libGit2Ver))));
	centred(f, esc("SQLite3: " + (_sqlite3Ver.empty() ? std::string("N/A") : u8(_sqlite3Ver))));

	f = frame(c, "Links");
	centred(f, "<a href=\"https://github.com/pnedev/comparePlus\">Help and Support</a>");
	centred(f, "<a href=\"https://github.com/pnedev/comparePlus/blob/master/Help.md\">User Guide</a>");

	gtk_widget_show_all(dlg);
	while (gtk_dialog_run(GTK_DIALOG(dlg)) == 1)
		gtk_show_uri_on_window(GTK_WINDOW(dlg), "https://www.paypal.com/paypalme/pnedev", GDK_CURRENT_TIME, nullptr);
	gtk_widget_destroy(dlg);
	return IDOK;
}
