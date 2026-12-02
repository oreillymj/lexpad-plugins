/*
 * ComparePlus for Notepad++ for Linux: Compare Options dialog (GTK).
 * Options, regex validation and regex history as in ComparePlus's Win32 CompareOptionsDialog.cpp
 * (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#include "CompareOptionsDialog.h"
#include <boost/regex.hpp>
#include "Compare.h"
#include "GtkDlg.h"

using namespace gtkdlg;

namespace {
bool isRegexValid(HWND parent, const std::wstring& regexStr)
{
	try {
		boost::wregex testRegex(regexStr, boost::regex::perl);
	} catch (boost::regex_error& err) {
		::MessageBoxA(parent, err.what(), "ComparePlus Bad Regex", MB_OK | MB_ICONWARNING);
		return false;
	}
	return true;
}
}

UINT CompareOptionsDialog::doDialog(UserSettings* s)
{
	GtkWidget* dlg = dialog(_hParent, "ComparePlus   Compare Options");
	gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* c = content(dlg);

	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(grid), 16);
	GtkWidget* f = frame(c, "Detect");
	gtk_box_pack_start(GTK_BOX(f), grid, FALSE, FALSE, 0);
	auto cell = [&](const char* label, bool v, int col, int row) {
		GtkWidget* w = gtk_check_button_new_with_label(label);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), v);
		gtk_grid_attach(GTK_GRID(grid), w, col, row, 1, 1);
		return w;
	};
	GtkWidget* moves = cell("Moves", s->DetectMoves, 0, 0);
	GtkWidget* subBlock = cell("Sub-block diffs", s->DetectSubBlockDiffs, 1, 0);
	GtkWidget* subLine = cell("Sub-line moves", s->DetectSubLineMoves, 0, 1);
	GtkWidget* chars = cell("Character diffs", s->DetectCharDiffs, 1, 1);

	grid = gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(grid), 16);
	f = frame(c, "Ignore");
	gtk_box_pack_start(GTK_BOX(f), grid, FALSE, FALSE, 0);
	GtkWidget* folded = cell("Folded lines", s->IgnoreFoldedLines, 0, 0);
	GtkWidget* hidden = cell("Hidden lines", s->IgnoreHiddenLines, 1, 0);
	GtkWidget* empty = cell("Empty lines", s->IgnoreEmptyLines, 0, 1);
	GtkWidget* icase = cell("Case", s->IgnoreCase, 0, 2);
	GtkWidget* eol = cell("Line endings (EOL)", s->IgnoreEOL, 1, 2);
	GtkWidget* chSpaces = cell("Changed spaces", s->IgnoreChangedSpaces, 0, 3);
	GtkWidget* allSpaces = cell("All spaces", s->IgnoreAllSpaces, 1, 3);

	f = frame(c, "Ignore line portions Regex (works per-line)");
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
	gtk_box_pack_start(GTK_BOX(f), row, FALSE, FALSE, 0);
	GtkWidget* enable = check(row, "Enable", s->IgnoreRegex);
	GtkWidget* highlight = check(row, "Highlight ignored portions", s->HighlightRegexIgnores);
	GtkWidget* combo = gtk_combo_box_text_new_with_entry();
	for (const auto& r : s->IgnoreRegexStr)
		if (!r.empty()) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), u8(r).c_str());
	if (!s->IgnoreRegexStr[0].empty()) gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
	gtk_box_pack_start(GTK_BOX(f), combo, FALSE, FALSE, 0);
	row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
	gtk_box_pack_start(GTK_BOX(f), row, FALSE, FALSE, 0);
	GtkWidget* modeIgnore = radio(row, nullptr, "Ignore matches", !s->InvertRegex);
	GtkWidget* modeMatch = radio(row, modeIgnore, "Compare matches", s->InvertRegex);
	GtkWidget* inclNomatch = check(f, "Compare also lines without match", s->InclRegexNomatchLines);
	auto syncRegex = [](GtkWidget*, gpointer p) {
		GtkWidget** w = static_cast<GtkWidget**>(p);
		bool en = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w[0]));
		for (int i = 1; i < 5; ++i) gtk_widget_set_sensitive(w[i], en);
		gtk_widget_set_sensitive(w[5], en && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w[4])));
	};
	GtkWidget* regexWidgets[6] = {enable, highlight, combo, modeIgnore, modeMatch, inclNomatch};
	g_signal_connect(enable, "toggled", G_CALLBACK(+syncRegex), regexWidgets);
	g_signal_connect(modeMatch, "toggled", G_CALLBACK(+syncRegex), regexWidgets);
	syncRegex(nullptr, regexWidgets);

	gtk_widget_show_all(dlg);
	UINT result = IDCANCEL;
	while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		if (on(enable)) {
			const gchar* txt = gtk_entry_get_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(combo))));
			std::wstring newRegex = wide(txt);
			if (!newRegex.empty()) {
				if (!isRegexValid(dlg, newRegex)) continue;
				s->moveRegexToHistory(std::move(newRegex));
			}
		}
		s->DetectMoves = on(moves);
		s->DetectSubBlockDiffs = on(subBlock);
		s->DetectSubLineMoves = on(subLine);
		s->DetectCharDiffs = on(chars);
		s->IgnoreEmptyLines = on(empty);
		s->IgnoreFoldedLines = on(folded);
		s->IgnoreHiddenLines = on(hidden);
		s->IgnoreChangedSpaces = on(chSpaces);
		s->IgnoreAllSpaces = on(allSpaces);
		s->IgnoreEOL = on(eol);
		s->IgnoreCase = on(icase);
		s->IgnoreRegex = on(enable);
		s->InvertRegex = on(modeMatch);
		s->InclRegexNomatchLines = on(inclNomatch);
		s->HighlightRegexIgnores = on(highlight);
		s->markAsDirty();
		result = IDOK;
		break;
	}
	gtk_widget_destroy(dlg);
	return result;
}
