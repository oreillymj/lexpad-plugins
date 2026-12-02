// JSON Viewer for Notepad++ for Linux: settings dialog (GTK). Labels and settings as in JSON
// Viewer's Win32 dialog (https://github.com/NPP-JSONViewer/JSON-Viewer, MIT licence).
#include "SettingsDlg.h"
#include <gtk/gtk.h>
#include "Profile.h"

SettingsDlg::SettingsDlg(HINSTANCE, HWND hParent, int, const std::wstring& configPath, std::shared_ptr<Setting>& pSetting)
    : m_hParent(hParent)
    , m_configPath(configPath)
    , m_pSetting(pSetting)
{
}

namespace {
GtkWidget* group(GtkWidget* grid, const char* title, int col, int row)
{
	GtkWidget* frame = gtk_frame_new(title);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	gtk_container_set_border_width(GTK_CONTAINER(box), 6);
	gtk_container_add(GTK_CONTAINER(frame), box);
	gtk_grid_attach(GTK_GRID(grid), frame, col, row, 1, 1);
	return box;
}

GtkWidget* radio(GtkWidget* box, GtkWidget* groupWith, const char* label, bool active)
{
	GtkWidget* r = groupWith ? gtk_radio_button_new_with_mnemonic_from_widget(GTK_RADIO_BUTTON(groupWith), label)
	                         : gtk_radio_button_new_with_mnemonic(nullptr, label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r), active);
	gtk_box_pack_start(GTK_BOX(box), r, FALSE, FALSE, 0);
	return r;
}

GtkWidget* check(GtkWidget* box, const char* label, bool active)
{
	GtkWidget* c = gtk_check_button_new_with_mnemonic(label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), active);
	gtk_box_pack_start(GTK_BOX(box), c, FALSE, FALSE, 0);
	return c;
}

bool on(GtkWidget* w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)); }
}

bool SettingsDlg::ShowDlg(bool bShow)
{
	if (!bShow) return false;
	Setting& s = *m_pSetting;
	GtkWidget* dlg = gtk_dialog_new_with_buttons("JSON Viewer Settings", GTK_WINDOW(m_hParent), GTK_DIALOG_MODAL,
	                                             "_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	gtk_window_set_resizable(GTK_WINDOW(dlg), FALSE);
	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_container_set_border_width(GTK_CONTAINER(grid), 10);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), grid);

	// left column: behaviour
	GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_grid_attach(GTK_GRID(grid), left, 0, 0, 1, 3);
	GtkWidget* cFollow = check(left, "_Follow current tab if it is json file", s.bFollowCurrentTab);
	GtkWidget* cAuto = check(left, "_Auto format json file when opened", s.bAutoFormat);
	GtkWidget* cComma = check(left, "Ignore trailing _comma", s.parseOptions.bIgnoreTrailingComma);
	GtkWidget* cComment = check(left, "Ignore co_mments in json", s.parseOptions.bIgnoreComment);
	GtkWidget* cHighlight = check(left, "Use json _highlighting", s.bUseJsonHighlight);
	GtkWidget* cUndef = check(left, "Replace value '_undefined' with 'null'", s.parseOptions.bReplaceUndefined);

	// right column: indentation, line ending, line formatting
	GtkWidget* ind = group(grid, " Indentation: ", 1, 0);
	GtkWidget* rIndAuto = radio(ind, nullptr, "Auto detect", s.indent.style == IndentStyle::AUTO);
	GtkWidget* rIndTab = radio(ind, rIndAuto, "Use tab", s.indent.style == IndentStyle::TAB);
	GtkWidget* spaceRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(ind), spaceRow, FALSE, FALSE, 0);
	GtkWidget* rIndSpace = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(rIndAuto), "Use space");
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(rIndSpace), s.indent.style == IndentStyle::SPACE);
	GtkWidget* spin = gtk_spin_button_new_with_range(1, 16, 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), s.indent.len);
	gtk_box_pack_start(GTK_BOX(spaceRow), rIndSpace, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(spaceRow), gtk_label_new("Count:"), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(spaceRow), spin, FALSE, FALSE, 0);
	gtk_widget_set_sensitive(spin, s.indent.style == IndentStyle::SPACE);
	g_signal_connect(rIndSpace, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer sp) {
		gtk_widget_set_sensitive(GTK_WIDGET(sp), gtk_toggle_button_get_active(b));
	}), spin);

	GtkWidget* eol = group(grid, " Line Ending: ", 1, 1);
	GtkWidget* rEolAuto = radio(eol, nullptr, "Auto detect", s.lineEnding == LineEnding::AUTO);
	GtkWidget* rEolWin = radio(eol, rEolAuto, "Windows (CR LF)", s.lineEnding == LineEnding::WINDOWS);
	GtkWidget* rEolUnix = radio(eol, rEolAuto, "Unix (LF)", s.lineEnding == LineEnding::UNIX);
	GtkWidget* rEolMac = radio(eol, rEolAuto, "Macintosh (CR)", s.lineEnding == LineEnding::MAC);

	GtkWidget* fmt = group(grid, " Line formatting: ", 1, 2);
	GtkWidget* rFmtDefault = radio(fmt, nullptr, "Default formatting", s.lineFormat == LineFormat::DEFAULT);
	GtkWidget* rFmtSingle = radio(fmt, rFmtDefault, "Format arrays on a single line", s.lineFormat == LineFormat::SINGLELINE);
	(void)rFmtSingle;
	(void)rEolMac;

	gtk_widget_show_all(dlg);
	while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		s.lineEnding = on(rEolAuto) ? LineEnding::AUTO : on(rEolWin) ? LineEnding::WINDOWS : on(rEolUnix) ? LineEnding::UNIX : LineEnding::MAC;
		s.indent.style = on(rIndAuto) ? IndentStyle::AUTO : on(rIndTab) ? IndentStyle::TAB : IndentStyle::SPACE;
		s.indent.len = static_cast<unsigned>(gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(spin)));
		s.lineFormat = on(rFmtDefault) ? LineFormat::DEFAULT : LineFormat::SINGLELINE;
		s.bFollowCurrentTab = on(cFollow);
		s.bAutoFormat = on(cAuto);
		s.bUseJsonHighlight = on(cHighlight);
		s.parseOptions.bIgnoreTrailingComma = on(cComma);
		s.parseOptions.bIgnoreComment = on(cComment);
		s.parseOptions.bReplaceUndefined = on(cUndef);
		if (ProfileSetting(m_configPath).SetSettings(s)) break;
		::MessageBox(m_hParent, JSON_ERR_SAVE_SETTING, JSON_ERROR_TITLE, MB_OK | MB_ICONERROR);
	}
	gtk_widget_destroy(dlg);
	return false;
}
