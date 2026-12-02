/*
 * ComparePlus for Notepad++ for Linux: "Git Diff since Commit" dialog (GTK).
 * Based on ComparePlus's Win32 GitCommitDialog.cpp (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#include "GitCommitDialog.h"
#include "GtkDlg.h"

using namespace gtkdlg;

UINT GitCommitDialog::doDialog(std::string& commit)
{
	GtkWidget* dlg = dialog(_hParent, "ComparePlus   Git Diff since Commit");
	gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* c = content(dlg);
	GtkWidget* l = gtk_label_new("Enter Git commit number, tag or branch name:");
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	gtk_box_pack_start(GTK_BOX(c), l, FALSE, FALSE, 0);
	GtkWidget* e = gtk_entry_new();
	gtk_entry_set_width_chars(GTK_ENTRY(e), 44);
	gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
	gtk_box_pack_start(GTK_BOX(c), e, FALSE, FALSE, 0);
	gtk_widget_show_all(dlg);

	UINT result = IDCANCEL;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		std::string txt = gtk_entry_get_text(GTK_ENTRY(e));
		const auto b = txt.find_first_not_of(" \t");
		const auto en = txt.find_last_not_of(" \t");
		if (b != std::string::npos) {
			commit = txt.substr(b, en - b + 1);
			result = IDOK;
		}
	}
	gtk_widget_destroy(dlg);
	return result;
}
