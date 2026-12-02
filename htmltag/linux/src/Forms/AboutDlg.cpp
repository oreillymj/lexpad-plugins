/*
  HTML Tag for Notepad++ for Linux: the About dialog (GTK).
  This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
*/
#include <gtk/gtk.h>
#include "AboutDlg.h"
#include "HtmlTag.h"

#ifndef HTMLTAG_LINUX_VERSION
#define HTMLTAG_LINUX_VERSION "1.6"
#endif

void AboutDlg::show() {
	GtkWidget* w = static_cast<GtkWidget*>(_data._nppHandle);
	GtkWindow* parent = nullptr;
	if (w && GTK_IS_WIDGET(w) && GTK_IS_WINDOW(gtk_widget_get_toplevel(w)))
		parent = GTK_WINDOW(gtk_widget_get_toplevel(w));

	std::string entities = HtmlTag::plugin.entities.string();
	std::string options = HtmlTag::plugin.optionsConfig.string();
	gchar* text = g_strdup_printf(
		"HTML and XML tag jumping and selection, HTML entity and Unicode character encoding and "
		"decoding, and auto-completion of entities and emoji shortcodes.\n\n"
		"Shortcuts: Alt+T find matching tag, Alt+F2 select matching tags, Alt+Shift+T select tag and "
		"contents, Ctrl+Alt+T select tag contents only, Ctrl+E encode entities, Ctrl+Alt+E encode "
		"entities with line breaks, Ctrl+Shift+E decode entities, Alt+J encode Unicode characters, "
		"Alt+Shift+J decode Unicode characters.\n\n"
		"Entity and emoji lists: %s\nOptions (Unicode escape prefix): %s\n\n"
		"Copyright (c) Robert Di Pardo and contributors, MPL-2.0.\n"
		"github.com/rdipardo/nppHTMLTag. Notepad++ for Linux port.",
		entities.c_str(), options.c_str());
	GtkWidget* d = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
		"HTML Tag " HTMLTAG_LINUX_VERSION);
	gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s", text);
	g_free(text);
	gtk_window_set_title(GTK_WINDOW(d), "About HTML Tag");
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}
