/*
 * ComparePlus for Notepad++ for Linux: small helpers shared by the GTK dialogs.
 * This program is free software; you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation; either version 3 of the
 * License, or (at your option) any later version.
 */
#pragma once

#include <windows.h>
#include <gtk/gtk.h>
#include <string>

namespace gtkdlg {

inline std::string u8(const std::wstring& w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w.c_str()), static_cast<glong>(w.size()), nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

inline std::wstring wide(const char* s)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s ? s : "", -1, &n);
	std::wstring r(reinterpret_cast<wchar_t*>(u), static_cast<size_t>(n));
	g_free(u);
	return r;
}

// A modal dialog with Cancel and OK (plus optional extra button ids), centred on the editor
inline GtkWidget* dialog(HWND parent, const char* title)
{
	GtkWidget* d = gtk_dialog_new();
	gtk_window_set_title(GTK_WINDOW(d), title);
	gtk_window_set_transient_for(GTK_WINDOW(d), parent ? GTK_WINDOW(parent) : nullptr);
	gtk_window_set_modal(GTK_WINDOW(d), TRUE);
	gtk_window_set_resizable(GTK_WINDOW(d), FALSE);
	return d;
}

inline GtkWidget* content(GtkWidget* dlg)
{
	GtkWidget* c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
	gtk_container_set_border_width(GTK_CONTAINER(c), 10);
	gtk_box_set_spacing(GTK_BOX(c), 8);
	return c;
}

inline GtkWidget* frame(GtkWidget* parentBox, const char* title, bool horizontal = false)
{
	GtkWidget* f = gtk_frame_new(title);
	GtkWidget* b = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 4);
	gtk_container_set_border_width(GTK_CONTAINER(b), 8);
	gtk_container_add(GTK_CONTAINER(f), b);
	if (GTK_IS_GRID(parentBox)) return b;   // caller attaches the frame itself
	gtk_box_pack_start(GTK_BOX(parentBox), f, FALSE, FALSE, 0);
	return b;
}

inline GtkWidget* framed(GtkWidget* grid, const char* title, int col, int row, int w = 1, int h = 1)
{
	GtkWidget* f = gtk_frame_new(title);
	GtkWidget* b = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_container_set_border_width(GTK_CONTAINER(b), 8);
	gtk_container_add(GTK_CONTAINER(f), b);
	gtk_grid_attach(GTK_GRID(grid), f, col, row, w, h);
	return b;
}

inline GtkWidget* check(GtkWidget* box, const char* label, bool on)
{
	GtkWidget* c = gtk_check_button_new_with_label(label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), on);
	gtk_box_pack_start(GTK_BOX(box), c, FALSE, FALSE, 0);
	return c;
}

inline GtkWidget* radio(GtkWidget* box, GtkWidget* group, const char* label, bool on)
{
	GtkWidget* r = group ? gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(group), label)
	                     : gtk_radio_button_new_with_label(nullptr, label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r), on);
	gtk_box_pack_start(GTK_BOX(box), r, FALSE, FALSE, 0);
	return r;
}

inline bool on(GtkWidget* w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)); }
inline void set(GtkWidget* w, bool v) { gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), v); }

// Windows COLORREF (0x00BBGGRR) <-> GdkRGBA
inline GdkRGBA rgba(int c)
{
	GdkRGBA r;
	r.red = (c & 0xFF) / 255.0;
	r.green = ((c >> 8) & 0xFF) / 255.0;
	r.blue = ((c >> 16) & 0xFF) / 255.0;
	r.alpha = 1;
	return r;
}

inline int colorref(const GdkRGBA& r)
{
	auto ch = [](double v) { return static_cast<int>(v * 255.0 + 0.5) & 0xFF; };
	return ch(r.red) | (ch(r.green) << 8) | (ch(r.blue) << 16);
}

} // namespace gtkdlg
