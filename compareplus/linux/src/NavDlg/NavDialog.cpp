/*
 * ComparePlus for Notepad++ for Linux: Navigation bar (GTK).
 * Logic follows ComparePlus's Win32 NavDialog.cpp (Copyright (C) 2016-2026 Pavel Nedev,
 * GPL-3.0-or-later): each view's diff markers are reduced to one colour per "bitmap line",
 * drawn scaled to the panel height, with the visible part of each view shown as a selector.
 */
#include "NavDialog.h"
#include "NppHelpers.h"
#include "Strings.h"
#include <Docking.h>
#include <algorithm>

namespace {
const int cSpace = 0;

void setSource(cairo_t* cr, int c, double alpha = 1.0)
{
	cairo_set_source_rgba(cr, (c & 0xFF) / 255.0, ((c >> 8) & 0xFF) / 255.0, ((c >> 16) & 0xFF) / 255.0, alpha);
}
}

void NavDialog::NavView::updateFirstVisible()
{
	m_firstVisible = CallScintilla(m_view, SCI_GETFIRSTVISIBLELINE, 0, 0);
}

int NavDialog::NavView::docToBmpLine(intptr_t docLine) const
{
	if (m_lineMap.empty())
		return static_cast<int>(docLine);
	const int max = static_cast<int>(m_lineMap.size());
	for (int i = 0; i < max; ++i)
		if (docLine <= m_lineMap[i])
			return i + 1;
	return max;
}

void NavDialog::NavView::paint(cairo_t* cr, int xPos, int yPos, int width, int height, int hScale, int hOffset,
		int selColor) const
{
	const int usefulHeight = (maxBmpLines() - hOffset) * hScale;
	int h = (height - usefulHeight) > 0 ? usefulHeight : height;
	if (h <= 0)
		return;

	// View contents: one band of hScale pixels per bitmap line
	const int bmpLines = h / hScale;
	for (int i = 0; i < bmpLines; ++i) {
		const int idx = hOffset + i;
		if (idx < 0 || idx >= static_cast<int>(m_bmp.size())) break;
		setSource(cr, m_bmp[idx]);
		cairo_rectangle(cr, xPos + 1, yPos + 1 + i * hScale, width, hScale);
		cairo_fill(cr);
	}

	// View border
	cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
	cairo_set_line_width(cr, 1);
	cairo_rectangle(cr, xPos + 0.5, yPos + 0.5, width + 1, h + 1);
	cairo_stroke(cr);

	intptr_t firstVisible = getDocLineFromVisible(m_view, m_firstVisible);
	intptr_t lastVisible = m_firstVisible + CallScintilla(m_view, SCI_LINESONSCREEN, 0, 0);
	lastVisible = getDocLineFromVisible(m_view, lastVisible);
	if (firstVisible == lastVisible)
		++lastVisible;

	firstVisible = docToBmpLine(firstVisible);
	lastVisible = docToBmpLine(lastVisible);

	h /= hScale;
	// Selector is out of scope so don't draw it
	if (firstVisible > hOffset + h || lastVisible < hOffset)
		return;
	if (firstVisible < hOffset)
		firstVisible = hOffset;
	if (lastVisible > hOffset + h)
		lastVisible = hOffset + h;

	firstVisible *= hScale;
	lastVisible *= hScale;
	const int top = static_cast<int>(firstVisible + yPos - hOffset * hScale);
	const int bottom = static_cast<int>(lastVisible + yPos - hOffset * hScale + 2);

	setSource(cr, selColor, 80.0 / 255.0);
	cairo_rectangle(cr, xPos + 1, top + 1, width, bottom - top - 2);
	cairo_fill(cr);
	cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
	cairo_rectangle(cr, xPos + 0.5, top + 0.5, width + 1, bottom - top - 1);
	cairo_stroke(cr);
}

void NavDialog::create()
{
	if (m_panel)
		return;

	m_view[0].m_view = MAIN_VIEW;
	m_view[1].m_view = SUB_VIEW;

	m_panel = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	m_area = gtk_drawing_area_new();
	gtk_widget_set_size_request(m_area, 60, 60);
	gtk_widget_add_events(m_area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK |
			GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
	gtk_box_pack_start(GTK_BOX(m_panel), m_area, TRUE, TRUE, 0);
	m_adj = gtk_adjustment_new(0, 0, 1, 1, 1, 1);
	m_scroll = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, m_adj);
	gtk_widget_set_no_show_all(m_scroll, TRUE);
	gtk_box_pack_start(GTK_BOX(m_panel), m_scroll, FALSE, FALSE, 0);

	g_signal_connect(m_area, "draw", G_CALLBACK(+[](GtkWidget*, cairo_t* cr, gpointer p) -> gboolean {
		static_cast<NavDialog*>(p)->onDraw(cr);
		return TRUE;
	}), this);
	g_signal_connect(m_area, "size-allocate", G_CALLBACK(+[](GtkWidget*, GdkRectangle*, gpointer p) {
		auto* d = static_cast<NavDialog*>(p);
		if (!d->isVisible()) return;
		if (gtk_widget_get_allocated_height(d->m_area) != d->m_bmpHeight) d->createBitmaps();   // reduction depends on the height
		else d->setScalingFactor();
	}), this);
	g_signal_connect(m_area, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* e, gpointer p) -> gboolean {
		if (e->button == 1 && e->type == GDK_BUTTON_PRESS)
			static_cast<NavDialog*>(p)->setPos(static_cast<int>(e->x), static_cast<int>(e->y));
		return TRUE;
	}), this);
	g_signal_connect(m_area, "motion-notify-event", G_CALLBACK(+[](GtkWidget*, GdkEventMotion* e, gpointer p) -> gboolean {
		if (e->state & GDK_BUTTON1_MASK)
			static_cast<NavDialog*>(p)->setPos(static_cast<int>(e->x), static_cast<int>(e->y));
		return TRUE;
	}), this);
	g_signal_connect(m_area, "scroll-event", G_CALLBACK(+[](GtkWidget*, GdkEventScroll* e, gpointer p) -> gboolean {
		auto* d = static_cast<NavDialog*>(p);
		static double acc = 0;
		if (e->direction == GDK_SCROLL_UP) d->onMouseWheel(1);
		else if (e->direction == GDK_SCROLL_DOWN) d->onMouseWheel(-1);
		else if (e->direction == GDK_SCROLL_SMOOTH) {
			acc += e->delta_y;
			while (acc <= -1) { d->onMouseWheel(1); acc += 1; }
			while (acc >= 1) { d->onMouseWheel(-1); acc -= 1; }
		}
		return TRUE;
	}), this);
	g_signal_connect(m_adj, "value-changed", G_CALLBACK(+[](GtkAdjustment*, gpointer p) {
		gtk_widget_queue_draw(static_cast<NavDialog*>(p)->m_area);
	}), this);
	// The panel's close button hides it: same as the Win32 DMN_CLOSE handling
	g_signal_connect(m_panel, "hide", G_CALLBACK(+[](GtkWidget*, gpointer p) {
		auto* d = static_cast<NavDialog*>(p);
		if (!d->m_hiding && Settings.ShowNavBar) {
			ToggleNavigationBar();
			::SetFocus(getCurrentView());
		}
	}), this);

	m_header = Strings::get()["HDR_NAV_BAR"];
	if (m_header.empty()) m_header = L"Compare NavBar";

	tTbData data {};
	data.hClient = m_panel;
	data.pszName = m_header.c_str();
	data.uMask = DWS_DF_CONT_RIGHT;
	data.pszModuleName = L"ComparePlus.so";
	data.dlgID = CMD_NAV_BAR;
	::SendMessageW(nppData._nppHandle, NPPM_DMMREGASDCKDLG, 0, reinterpret_cast<LPARAM>(&data));
}

void NavDialog::Update()
{
	if (!isVisible())
		return;

	// Bitmap needs to be recreated
	if (m_view[0].m_lines != getLinesCount(m_view[0].m_view) || m_view[1].m_lines != getLinesCount(m_view[1].m_view)) {
		Show();
	} else {
		m_view[0].updateFirstVisible();
		m_view[1].updateFirstVisible();
		updateScroll();
		gtk_widget_queue_draw(m_area);
	}
}

void NavDialog::Show()
{
	HWND hwnd = getCurrentView();
	create();
	m_view[0].m_lines = getLinesCount(m_view[0].m_view);
	m_view[1].m_lines = getLinesCount(m_view[1].m_view);
	::SendMessageW(nppData._nppHandle, NPPM_DMMSHOW, 0, reinterpret_cast<LPARAM>(m_panel));
	createBitmaps();
	gtk_widget_queue_draw(m_area);
	::SetFocus(hwnd);
}

void NavDialog::Hide()
{
	if (!m_panel)
		return;
	HWND hwnd = getCurrentView();
	m_hiding = true;
	::SendMessageW(nppData._nppHandle, NPPM_DMMHIDE, 0, reinterpret_cast<LPARAM>(m_panel));
	m_hiding = false;
	for (NavView& v : m_view) {
		v.m_bmp.clear();
		v.m_lineMap.clear();
	}
	::SetFocus(hwnd);
}

void NavDialog::createBitmaps()
{
	const int areaHeight = gtk_widget_get_allocated_height(m_area);
	m_bmpHeight = areaHeight;
	const intptr_t maxLines = std::max(m_view[0].m_lines, m_view[1].m_lines);
	const int maxHeight = std::max(1, areaHeight - 2 * cSpace - 2);

	intptr_t reductionRatio = maxLines / maxHeight;
	if (reductionRatio && (maxLines % maxHeight))
		++reductionRatio;

	for (NavView& v : m_view) {
		v.m_lineMap.clear();
		v.m_bmp.assign(reductionRatio ? 0 : static_cast<size_t>(v.m_lines), m_clr._default);

		intptr_t skipLine = reductionRatio;
		int prevMarker = m_clr._default;

		for (intptr_t i = 0; i < v.m_lines; ++i) {
			int marker = static_cast<int>(CallScintilla(v.m_view, SCI_MARKERGET, i, 0));
			if (!marker && !reductionRatio)
				continue;

			if (marker & MARKER_MASK_ADDED)			marker = m_clr.added;
			else if (marker & MARKER_MASK_REMOVED)	marker = m_clr.removed;
			else if (marker & MARKER_MASK_MOVED)	marker = m_clr.moved;
			else if (marker & MARKER_MASK_CHANGED)	marker = m_clr.changed;
			else if (reductionRatio)				marker = m_clr._default;
			else
				continue;

			if (reductionRatio) {
				if (prevMarker == marker)
					--skipLine;
				if (prevMarker != marker || !skipLine) {
					skipLine = reductionRatio;
					prevMarker = marker;
					v.m_lineMap.push_back(i);
					v.m_bmp.push_back(marker);
				}
			} else {
				v.m_bmp[static_cast<size_t>(i)] = marker;
			}
		}
	}

	setScalingFactor();
}

void NavDialog::setScalingFactor()
{
	const int w = gtk_widget_get_allocated_width(m_area);
	const int hAll = gtk_widget_get_allocated_height(m_area);
	if (hAll <= 1)
		return;

	m_view[0].m_lines = getLinesCount(m_view[0].m_view);
	m_view[1].m_lines = getLinesCount(m_view[1].m_view);
	m_view[0].updateFirstVisible();
	m_view[1].updateFirstVisible();

	m_maxBmpLines = std::max(1, std::max(m_view[0].maxBmpLines(), m_view[1].maxBmpLines()));
	m_syncView = (m_maxBmpLines == m_view[0].maxBmpLines()) ? &m_view[0] : &m_view[1];

	m_navViewWidth1 = (w - 2 * cSpace - 3) / 2;
	m_navViewWidth2 = w - 2 * cSpace - 3 - m_navViewWidth1;
	m_navHeight = hAll - 2 * cSpace - 2;

	m_pixelsPerLine = m_navHeight / m_maxBmpLines;
	const bool wantScroller = (m_pixelsPerLine == 0);
	if (wantScroller) {
		m_pixelsPerLine = 1;
		gtk_adjustment_configure(m_adj, gtk_adjustment_get_value(m_adj), 0, m_maxBmpLines * m_pixelsPerLine,
				1, m_navHeight, m_navHeight);
	} else {
		if (m_pixelsPerLine > 5)
			m_pixelsPerLine = 5;
		m_navHeight = m_pixelsPerLine * m_maxBmpLines;
	}

	// Showing/hiding the scroll bar re-allocates the area, so do it outside size-allocate
	if (wantScroller != m_wantScroller) {
		m_wantScroller = wantScroller;
		g_idle_add(+[](gpointer p) -> gboolean {
			auto* d = static_cast<NavDialog*>(p);
			gtk_widget_set_visible(d->m_scroll, d->m_wantScroller);
			return G_SOURCE_REMOVE;
		}, this);
	}

	updateScroll();
	gtk_widget_queue_draw(m_area);
}

int NavDialog::scrollOffset() const
{
	return (m_scroll && gtk_widget_get_visible(m_scroll)) ? static_cast<int>(gtk_adjustment_get_value(m_adj)) : 0;
}

void NavDialog::setPos(int x, int y)
{
	y -= (cSpace + 1);
	if (y < 0 || x < (cSpace + 1) || x > (m_navViewWidth1 + m_navViewWidth2 + cSpace + 2) || m_pixelsPerLine <= 0)
		return;

	NavView* currentView;
	const int offset = scrollOffset();

	if (x < m_navViewWidth1 + cSpace + 1) {
		if (y > std::min((m_view[0].maxBmpLines() - offset) * m_pixelsPerLine, m_navHeight))
			return;
		currentView = &m_view[0];
	} else {
		if (y > std::min((m_view[1].maxBmpLines() - offset) * m_pixelsPerLine, m_navHeight))
			return;
		currentView = &m_view[1];
	}

	const intptr_t currentLine = currentView->bmpToDocLine((y + offset * m_pixelsPerLine) / m_pixelsPerLine);
	centerAt(currentView->m_view, currentLine);

	if (Settings.FollowingCaret) {
		::SetFocus(getView(currentView->m_view));
		if (Settings.HideMatches || Settings.HideNewLines || Settings.HideChangedLines || Settings.HideMovedLines ||
				Settings.ShowOnlySelections)
			gotoClosestUnhiddenLine(currentView->m_view, currentLine);
		else
			CallScintilla(currentView->m_view, SCI_SETEMPTYSELECTION, getLineStart(currentView->m_view, currentLine), 0);
	} else {
		::SetFocus(getCurrentView());
	}
}

void NavDialog::onMouseWheel(int rolls)
{
	const intptr_t linesOnScreen = CallScintilla(m_syncView->m_view, SCI_LINESONSCREEN, 0, 0);
	const intptr_t lastVisible = getVisibleFromDocLine(m_syncView->m_view, m_syncView->m_lines);

	intptr_t firstVisible = m_syncView->m_firstVisible - rolls * linesOnScreen;
	if (firstVisible > lastVisible - linesOnScreen)
		firstVisible = lastVisible - linesOnScreen;
	if (firstVisible < 0)
		firstVisible = 0;

	CallScintilla(m_syncView->m_view, SCI_SETFIRSTVISIBLELINE, firstVisible, 0);
}

int NavDialog::updateScroll()
{
	if (!m_wantScroller)
		return 0;

	const intptr_t firstVisible1 = getDocLineFromVisible(m_view[0].m_view, m_view[0].m_firstVisible);
	const intptr_t firstVisible2 = getDocLineFromVisible(m_view[1].m_view, m_view[1].m_firstVisible);
	intptr_t lastVisible1 = m_view[0].m_firstVisible + CallScintilla(m_view[0].m_view, SCI_LINESONSCREEN, 0, 0);
	intptr_t lastVisible2 = m_view[1].m_firstVisible + CallScintilla(m_view[1].m_view, SCI_LINESONSCREEN, 0, 0);
	lastVisible1 = getDocLineFromVisible(m_view[0].m_view, lastVisible1);
	lastVisible2 = getDocLineFromVisible(m_view[1].m_view, lastVisible2);

	const intptr_t firstVisible = std::min(firstVisible1, firstVisible2);
	const intptr_t lastVisible = std::max(lastVisible1, lastVisible2);
	const NavView* const firstSync = (firstVisible == firstVisible1) ? &m_view[0] : &m_view[1];
	const NavView* const lastSync = (lastVisible == lastVisible1) ? &m_view[0] : &m_view[1];

	int currentScroll = static_cast<int>(gtk_adjustment_get_value(m_adj));
	if (firstSync->bmpToDocLine(currentScroll) > firstVisible) {
		currentScroll = firstSync->docToBmpLine(firstVisible);
		gtk_adjustment_set_value(m_adj, currentScroll);
	} else if (lastSync->bmpToDocLine(currentScroll + m_navHeight - 1) < lastVisible) {
		currentScroll = lastSync->docToBmpLine(lastVisible) - m_navHeight;
		gtk_adjustment_set_value(m_adj, currentScroll);
	}
	return currentScroll;
}

void NavDialog::onDraw(cairo_t* cr)
{
	setSource(cr, m_clr._default);
	cairo_paint(cr);

	// If side bar is too small, don't draw anything
	if (m_navViewWidth1 < 5 || m_navHeight < 5)
		return;

	const int offset = scrollOffset();
	const int sel = m_clr._default ^ 0xFFFFFF;

	if (m_view[0].maxBmpLines() > offset)
		m_view[0].paint(cr, cSpace, cSpace, m_navViewWidth1, m_navHeight, m_pixelsPerLine, offset, sel);
	if (m_view[1].maxBmpLines() > offset)
		m_view[1].paint(cr, m_navViewWidth1 + cSpace + 1, cSpace, m_navViewWidth2, m_navHeight, m_pixelsPerLine,
				offset, sel);
}
