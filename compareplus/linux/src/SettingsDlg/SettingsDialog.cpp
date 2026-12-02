/*
 * ComparePlus for Notepad++ for Linux: Settings dialog (GTK).
 * Settings, value limits and Reset defaults as in ComparePlus's Win32 SettingsDialog.cpp
 * (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#include "SettingsDialog.h"
#include "NppHelpers.h"
#include "GtkDlg.h"

using namespace gtkdlg;

namespace {
const int c_Part_transp_min = 0, c_Part_transp_max = 100;
const int c_Caret_line_transp_min = 0, c_Caret_line_transp_max = 100;
const int c_Change_resembl_min = 1, c_Change_resembl_max = 99;

struct Ui {
	GtkWidget *firstNew, *firstOld, *newInSub, *oldInSub, *toPrev, *toNext;
	GtkWidget *stSummary, *stOptions, *stDisabled;
	GtkWidget *encodings, *manualSync, *closeOnMatch, *hideMargin, *neverMarkIgnored;
	GtkWidget *followCaret, *wrapAround, *noBlinking, *gotoFirst;
	GtkWidget *added, *removed, *moved, *changed, *addedPart, *removedPart, *movedPart;
	GtkWidget *partTransp, *caretTransp, *resembl;
};

void setColor(GtkWidget* b, int c)
{
	GdkRGBA r = rgba(c);
	gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(b), &r);
}

int getColor(GtkWidget* b)
{
	GdkRGBA r;
	gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(b), &r);
	return colorref(r);
}

void setParams(Ui& u, UserSettings& s)
{
	set(s.FirstFileIsNew ? u.firstNew : u.firstOld, true);
	set(s.NewFileViewId == SUB_VIEW ? u.newInSub : u.oldInSub, true);
	set(s.CompareToPrev ? u.toPrev : u.toNext, true);
	set(s.StatusInfo == StatusType::DIFFS_SUMMARY ? u.stSummary :
		s.StatusInfo == StatusType::COMPARE_OPTIONS ? u.stOptions : u.stDisabled, true);
	set(u.encodings, s.EncodingsCheck);
	set(u.manualSync, s.ManualSyncCheck);
	set(u.closeOnMatch, s.PromptToCloseOnMatch);
	set(u.hideMargin, s.HideMargin);
	set(u.neverMarkIgnored, s.NeverMarkIgnored);
	set(u.followCaret, s.FollowingCaret);
	set(u.wrapAround, s.WrapAround);
	set(u.noBlinking, s.NoBlinking);
	set(u.gotoFirst, s.GotoFirstDiff);
	setColor(u.added, s.colors().added);
	setColor(u.removed, s.colors().removed);
	setColor(u.moved, s.colors().moved);
	setColor(u.changed, s.colors().changed);
	setColor(u.addedPart, s.colors().added_part);
	setColor(u.removedPart, s.colors().removed_part);
	setColor(u.movedPart, s.colors().moved_part);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(u.partTransp), s.colors().part_transparency);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(u.caretTransp), s.colors().caret_line_transparency);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(u.resembl), s.ChangedResemblPercent);
}

void getParams(Ui& u, UserSettings& s)
{
	s.FirstFileIsNew = on(u.firstNew);
	s.NewFileViewId = on(u.newInSub) ? SUB_VIEW : MAIN_VIEW;
	s.CompareToPrev = on(u.toPrev);
	s.StatusInfo = on(u.stSummary) ? StatusType::DIFFS_SUMMARY :
		on(u.stOptions) ? StatusType::COMPARE_OPTIONS : StatusType::STATUS_DISABLED;
	s.EncodingsCheck = on(u.encodings);
	s.ManualSyncCheck = on(u.manualSync);
	s.PromptToCloseOnMatch = on(u.closeOnMatch);
	s.HideMargin = on(u.hideMargin);
	s.NeverMarkIgnored = on(u.neverMarkIgnored);
	s.FollowingCaret = on(u.followCaret);
	s.WrapAround = on(u.wrapAround);
	s.NoBlinking = on(u.noBlinking);
	s.GotoFirstDiff = on(u.gotoFirst);
	s.colors().added = getColor(u.added);
	s.colors().removed = getColor(u.removed);
	s.colors().moved = getColor(u.moved);
	s.colors().changed = getColor(u.changed);
	s.colors().added_part = getColor(u.addedPart);
	s.colors().removed_part = getColor(u.removedPart);
	s.colors().moved_part = getColor(u.movedPart);
	s.colors().part_transparency = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(u.partTransp));
	s.colors().caret_line_transparency = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(u.caretTransp));
	s.ChangedResemblPercent = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(u.resembl));
}

void resetToDefaults(Ui& u)
{
	UserSettings s;
	s.FirstFileIsNew = (bool) DEFAULT_FIRST_IS_NEW;
	s.NewFileViewId = DEFAULT_NEW_IN_SUB_VIEW ? SUB_VIEW : MAIN_VIEW;
	s.CompareToPrev = (bool) DEFAULT_COMPARE_TO_PREV;
	s.EncodingsCheck = (bool) DEFAULT_ENCODINGS_CHECK;
	s.ManualSyncCheck = (bool) DEFAULT_MANUAL_SYNC_CHECK;
	s.PromptToCloseOnMatch = (bool) DEFAULT_PROMPT_CLOSE_ON_MATCH;
	s.HideMargin = (bool) DEFAULT_HIDE_MARGIN;
	s.NeverMarkIgnored = (bool) DEFAULT_NEVER_MARK_IGNORED;
	s.FollowingCaret = (bool) DEFAULT_FOLLOWING_CARET;
	s.WrapAround = (bool) DEFAULT_WRAP_AROUND;
	s.NoBlinking = (bool) DEFAULT_NO_BLINKING;
	s.GotoFirstDiff = (bool) DEFAULT_GOTO_FIRST_DIFF;
	s.StatusInfo = static_cast<StatusType>(DEFAULT_STATUS_INFO);
	if (isDarkMode()) {
		s.useDarkColors();
		s.colors().added = DEFAULT_ADDED_COLOR_DARK;
		s.colors().removed = DEFAULT_REMOVED_COLOR_DARK;
		s.colors().moved = DEFAULT_MOVED_COLOR_DARK;
		s.colors().changed = DEFAULT_CHANGED_COLOR_DARK;
		s.colors().added_part = DEFAULT_PART_COLOR_DARK;
		s.colors().removed_part = DEFAULT_PART_COLOR_DARK;
		s.colors().moved_part = DEFAULT_MOVED_PART_COLOR_DARK;
		s.colors().part_transparency = DEFAULT_PART_TRANSP_DARK;
		s.colors().caret_line_transparency = DEFAULT_CARET_LINE_TRANSP_DARK;
	} else {
		s.useLightColors();
		s.colors().added = DEFAULT_ADDED_COLOR;
		s.colors().removed = DEFAULT_REMOVED_COLOR;
		s.colors().moved = DEFAULT_MOVED_COLOR;
		s.colors().changed = DEFAULT_CHANGED_COLOR;
		s.colors().added_part = DEFAULT_PART_COLOR;
		s.colors().removed_part = DEFAULT_PART_COLOR;
		s.colors().moved_part = DEFAULT_MOVED_PART_COLOR;
		s.colors().part_transparency = DEFAULT_PART_TRANSP;
		s.colors().caret_line_transparency = DEFAULT_CARET_LINE_TRANSP;
	}
	s.ChangedResemblPercent = DEFAULT_CHANGED_RESEMBLANCE;
	setParams(u, s);
}

GtkWidget* colorRow(GtkWidget* grid, int row, const char* label)
{
	GtkWidget* l = gtk_label_new(label);
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	gtk_widget_set_hexpand(l, TRUE);
	gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
	GtkWidget* b = gtk_color_button_new();
	gtk_grid_attach(GTK_GRID(grid), b, 1, row, 1, 1);
	return b;
}

GtkWidget* spinRow(GtkWidget* grid, int row, const char* label, int lo, int hi)
{
	GtkWidget* l = gtk_label_new(label);
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
	gtk_label_set_max_width_chars(GTK_LABEL(l), 24);
	gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
	GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 5);
	gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
	gtk_widget_set_valign(s, GTK_ALIGN_CENTER);
	gtk_grid_attach(GTK_GRID(grid), s, 1, row, 1, 1);
	return s;
}
}

UINT SettingsDialog::doDialog(UserSettings* s)
{
	enum { RESPONSE_RESET = 1 };
	GtkWidget* dlg = dialog(_hParent, "ComparePlus   Settings");
	gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Reset", RESPONSE_RESET, "_Cancel", GTK_RESPONSE_CANCEL,
			"_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* c = content(dlg);

	GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
	gtk_box_pack_start(GTK_BOX(c), top, TRUE, TRUE, 0);
	Ui u {};

	// Main: left column of radio groups, right column of misc. options
	GtkWidget* mainBox = frame(top, "Main", true);
	GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_box_pack_start(GTK_BOX(mainBox), left, FALSE, FALSE, 0);
	GtkWidget* f = frame(left, "Set as First to Compare");
	u.firstNew = radio(f, nullptr, "Set as new file", false);
	u.firstOld = radio(f, u.firstNew, "Set as old file", false);
	f = frame(left, "Files Position");
	u.newInSub = radio(f, nullptr, "New file in right view", false);
	u.oldInSub = radio(f, u.newInSub, "Old file in right view", false);
	f = frame(left, "Default Compare in Single-View");
	u.toPrev = radio(f, nullptr, "Current and previous files", false);
	u.toNext = radio(f, u.toPrev, "Current and next files", false);
	f = frame(left, "Compare StatusBar Info");
	u.stSummary = radio(f, nullptr, "Diffs summary", false);
	u.stOptions = radio(f, u.stSummary, "Compare options", false);
	u.stDisabled = radio(f, u.stSummary, "Disabled", false);

	f = frame(mainBox, "Misc.");
	u.encodings = check(f, "Warn about encodings mismatch", false);
	u.manualSync = check(f, "Warn about active manual sync points", false);
	u.closeOnMatch = check(f, "Prompt to close files on match", false);
	u.hideMargin = check(f, "Hide compare margin", false);
	u.neverMarkIgnored = check(f, "Never colorize ignored lines", false);
	u.followCaret = check(f, "Move caret on navigation", false);
	u.wrapAround = check(f, "Wrap around diffs on navigation", false);
	u.noBlinking = check(f, "Don't blink first/last diff lines", false);
	u.gotoFirst = check(f, "Go to first diff after re-Compare", false);

	// Coloring
	f = frame(top, "Coloring");
	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
	gtk_box_pack_start(GTK_BOX(f), grid, FALSE, FALSE, 0);
	u.added = colorRow(grid, 0, "Added line");
	u.removed = colorRow(grid, 1, "Removed line");
	u.moved = colorRow(grid, 2, "Moved line");
	u.changed = colorRow(grid, 3, "Changed line");
	u.addedPart = colorRow(grid, 4, "Added part");
	u.removedPart = colorRow(grid, 5, "Removed part");
	u.movedPart = colorRow(grid, 6, "Moved part");
	u.partTransp = spinRow(grid, 7, "Part transparency [%]", c_Part_transp_min, c_Part_transp_max);
	u.caretTransp = spinRow(grid, 8, "Caret line transparency [%]", c_Caret_line_transp_min, c_Caret_line_transp_max);
	u.resembl = spinRow(grid, 9, "Min line resemblance to mark as changed [%]", c_Change_resembl_min, c_Change_resembl_max);

	setParams(u, *s);
	gtk_widget_show_all(dlg);

	UINT result = IDCANCEL;
	for (;;) {
		const int r = gtk_dialog_run(GTK_DIALOG(dlg));
		if (r == RESPONSE_RESET) {
			resetToDefaults(u);
			continue;
		}
		if (r == GTK_RESPONSE_OK) {
			getParams(u, *s);
			s->markAsDirty();
			result = IDOK;
		}
		break;
	}
	gtk_widget_destroy(dlg);
	return result;
}
