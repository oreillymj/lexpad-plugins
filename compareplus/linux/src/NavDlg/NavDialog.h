/*
 * ComparePlus for Notepad++ for Linux: Navigation bar (GTK, docked on the right).
 * Drawing, scaling, scrolling and click-to-navigate logic follow ComparePlus's Win32 NavDialog
 * (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later); the panel is a GtkDrawingArea with
 * a GtkScrollbar, docked through NPPM_DMMREGASDCKDLG.
 */
#pragma once

#include "Compare.h"
#include <gtk/gtk.h>
#include <cstdint>
#include <string>
#include <vector>

class NavDialog
{
public:
	NavDialog() = default;
	~NavDialog() = default;
	NavDialog(const NavDialog&) = delete;
	NavDialog& operator=(const NavDialog&) = delete;

	void init(HINSTANCE) {}
	void destroy() {}
	void Show();
	void Hide();
	bool isVisible() const { return m_panel && gtk_widget_get_visible(m_panel); }

	bool SetColors(const ColorSettings& colors, bool isDarkMode = false)
	{
		m_clr = colors;
		m_isDarkMode = isDarkMode;
		if (isVisible()) {
			Show();
			return true;
		}
		return false;
	}

	void Update();

private:
	struct NavView
	{
		int m_view = 0;
		intptr_t m_firstVisible = 0;
		intptr_t m_lines = 0;
		std::vector<int> m_bmp;              // one COLORREF per bitmap line
		std::vector<intptr_t> m_lineMap;     // bitmap line -> doc line when reduced

		void updateFirstVisible();
		int maxBmpLines() const { return static_cast<int>(m_lineMap.empty() ? m_lines : m_lineMap.size()); }
		intptr_t bmpToDocLine(int bmpLine) const
		{
			if (bmpLine < 0) return 0;
			if (m_lineMap.empty()) return bmpLine;
			if (bmpLine < static_cast<int>(m_lineMap.size())) return m_lineMap[bmpLine];
			return m_lineMap.back();
		}
		int docToBmpLine(intptr_t docLine) const;
		void paint(cairo_t* cr, int xPos, int yPos, int width, int height, int hScale, int hOffset,
				int selColor) const;
	};

	void create();
	void createBitmaps();
	void setScalingFactor();
	void setPos(int x, int y);
	void onMouseWheel(int rolls);
	int updateScroll();
	int scrollOffset() const;
	void onDraw(cairo_t* cr);

	GtkWidget* m_panel = nullptr;
	GtkWidget* m_area = nullptr;
	GtkWidget* m_scroll = nullptr;
	GtkAdjustment* m_adj = nullptr;
	std::wstring m_header;
	ColorSettings m_clr {};
	bool m_isDarkMode = false;
	bool m_hiding = false;
	bool m_wantScroller = false;
	int m_bmpHeight = 0;     // panel height the bitmaps were built for
	int m_navViewWidth1 = 0;
	int m_navViewWidth2 = 0;
	int m_navHeight = 0;
	int m_pixelsPerLine = 1;
	int m_maxBmpLines = 0;
	NavView m_view[2];
	NavView* m_syncView = &m_view[0];
};
