// JSON Viewer for Notepad++ for Linux: About box (GTK), with the text of JSON Viewer's Win32 one.
#include "AboutDlg.h"
#include <gtk/gtk.h>

#ifndef JSONVIEWER_VERSION
#define JSONVIEWER_VERSION "2.2.1"
#endif

AboutDlg::AboutDlg(HINSTANCE, HWND hParent, int)
    : m_hParent(hParent)
{
}

bool AboutDlg::ShowDlg(bool bShow)
{
	if (!bShow) return false;
	const gchar* authors[] = {"Kapil Ratnani (developer)", "Rajendra Singh (maintainer) <singh.rajen15@gmail.com>", nullptr};
	GtkWidget* dlg = gtk_about_dialog_new();
	gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(m_hParent));
	gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
	gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(dlg), "JSON Viewer");
	gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(dlg), JSONVIEWER_VERSION);
	gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(dlg),
	    "Hopefully a decent JSON plugin for Notepad++ which can validate, format and compress any JSON file.\n\n"
	    "Report an issue: https://github.com/NPP-JSONViewer/JSON-Viewer/issues\n\nSpecial thanks to Don Ho for Notepad++.");
	gtk_about_dialog_set_website(GTK_ABOUT_DIALOG(dlg), "https://github.com/NPP-JSONViewer/JSON-Viewer");
	gtk_about_dialog_set_website_label(GTK_ABOUT_DIALOG(dlg), "Source code");
	gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(dlg), authors);
	gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(dlg), GTK_LICENSE_MIT_X11);
	gtk_about_dialog_set_logo_icon_name(GTK_ABOUT_DIALOG(dlg), "text-x-generic");
	gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);
	return false;
}
