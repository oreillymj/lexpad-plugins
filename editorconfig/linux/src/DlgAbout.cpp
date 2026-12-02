// EditorConfig plugin for Notepad++ for Linux: GTK replacement for the Win32 About dialog.
// This program is free software; you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation; either version 2 of
// the License, or (at your option) any later version.
#include <windows.h>
#include <gtk/gtk.h>
#include <string>
#include "PluginDefinition.hpp"
#include "DlgAbout.hpp"

#ifndef EC_PLUGIN_VERSION
#define EC_PLUGIN_VERSION "0.4.0"
#endif

void showAboutDlg()
{
	int major = 0, minor = 0, subminor = 0;
	editorconfig_get_version(&major, &minor, &subminor);
	std::string comments = "Applies .editorconfig settings (indentation, end of line, charset, trailing\n"
	                       "whitespace and final newline) to the files you edit.\n\nEditorConfig C Core " +
	                       std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(subminor);
	const gchar* authors[] = {"EditorConfig Team", nullptr};
	GtkWidget* dlg = gtk_about_dialog_new();
	gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(nppData._nppHandle));
	gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
	gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(dlg), "EditorConfig for Notepad++");
	gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(dlg), EC_PLUGIN_VERSION);
	gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(dlg), comments.c_str());
	gtk_about_dialog_set_website(GTK_ABOUT_DIALOG(dlg), "https://editorconfig.org");
	gtk_about_dialog_set_website_label(GTK_ABOUT_DIALOG(dlg), "editorconfig.org");
	gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(dlg), authors);
	gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(dlg), GTK_LICENSE_GPL_2_0);
	gtk_about_dialog_set_logo_icon_name(GTK_ABOUT_DIALOG(dlg), "text-x-generic");
	gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);
}
