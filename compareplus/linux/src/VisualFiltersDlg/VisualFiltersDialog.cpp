/*
 * ComparePlus for Notepad++ for Linux: Diffs Visual Filters dialog (GTK).
 * Check-box logic as in ComparePlus's Win32 VisualFiltersDialog.cpp
 * (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#include "VisualFiltersDialog.h"
#include "GtkDlg.h"

using namespace gtkdlg;

namespace {
struct Ui {
	GtkWidget *matches, *all, *newLines, *changed, *moved;
	bool syncing = false;
};

void refreshAll(Ui* u)
{
	const bool hideAll = on(u->newLines) && on(u->changed) && on(u->moved);
	u->syncing = true;
	set(u->all, hideAll);
	u->syncing = false;
	gtk_widget_set_sensitive(u->matches, !hideAll);
}
}

UINT VisualFiltersDialog::doDialog(UserSettings* s)
{
	GtkWidget* dlg = dialog(_hParent, "ComparePlus   Visual Filters");
	gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* c = content(dlg);

	GtkWidget* note = gtk_label_new("NOTE: First line can never be hidden");
	gtk_label_set_xalign(GTK_LABEL(note), 0);
	gtk_box_pack_start(GTK_BOX(c), note, FALSE, FALSE, 0);
	GtkWidget* f = frame(c, "Diffs Filters");
	Ui u {};
	u.matches = check(f, "Hide matches", s->HideMatches);
	u.all = check(f, "Hide all diffs", s->HideNewLines && s->HideChangedLines && s->HideMovedLines);
	u.newLines = check(f, "Hide added/removed lines", s->HideNewLines);
	u.changed = check(f, "Hide changed lines", s->HideChangedLines);
	u.moved = check(f, "Hide moved lines", s->HideMovedLines);
	for (GtkWidget* w : {u.newLines, u.changed, u.moved}) gtk_widget_set_margin_start(w, 16);
	GtkWidget* onlySel = check(c, "Show only compared selections", s->ShowOnlySelections);

	g_signal_connect(u.all, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer p) {
		auto* ui = static_cast<Ui*>(p);
		if (ui->syncing) return;
		const bool hideAll = gtk_toggle_button_get_active(b);
		ui->syncing = true;
		set(ui->newLines, hideAll);
		set(ui->changed, hideAll);
		set(ui->moved, hideAll);
		ui->syncing = false;
		gtk_widget_set_sensitive(ui->matches, !hideAll);
	}), &u);
	for (GtkWidget* w : {u.newLines, u.changed, u.moved})
		g_signal_connect(w, "toggled", G_CALLBACK(+[](GtkToggleButton*, gpointer p) {
			auto* ui = static_cast<Ui*>(p);
			if (!ui->syncing) refreshAll(ui);
		}), &u);
	refreshAll(&u);

	gtk_widget_show_all(dlg);
	UINT result = IDCANCEL;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		s->HideMatches = gtk_widget_get_sensitive(u.matches) && on(u.matches);
		s->HideNewLines = on(u.newLines);
		s->HideChangedLines = on(u.changed);
		s->HideMovedLines = on(u.moved);
		s->ShowOnlySelections = on(onlySel);
		s->markAsDirty();
		result = IDOK;
	}
	gtk_widget_destroy(dlg);
	return result;
}
