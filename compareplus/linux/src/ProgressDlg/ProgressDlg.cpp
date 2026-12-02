/*
 * ComparePlus for Notepad++ for Linux: compare progress window (GTK).
 * Phase arithmetic from ComparePlus's Win32 ProgressDlg.cpp
 * (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 */
#include "ProgressDlg.h"
#include <stdexcept>
#include "Compare.h"

const std::string ProgressDlg::cCancelledCause = "OpCancelled";

const int ProgressDlg::cPhases[] = {
	5,		// Docs1 hashes
	10,		// Docs2 hashes
	20,		// Docs diff
	90,		// Blocks diff
	100,	// Results colorization and presentation
};

progress_ptr ProgressDlg::Inst;

namespace {
std::string u8(const std::wstring& w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w.c_str()), static_cast<glong>(w.size()), nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

bool on_main_thread() { return g_main_context_is_owner(g_main_context_default()); }
}

progress_ptr& ProgressDlg::Open(const wchar_t* info)
{
	if (Inst) return Inst;
	Inst.reset(new ProgressDlg);
	if (info) Inst->SetInfo(info);
	return Inst;
}

ProgressDlg::ProgressDlg()
{
	_startTime = g_get_monotonic_time();
	_phaseRange = cPhases[0];
	_max = _phaseRange;
}

ProgressDlg::~ProgressDlg()
{
	if (_win) gtk_widget_destroy(_win);
	if (nppData._nppHandle) gtk_widget_set_sensitive(GTK_WIDGET(nppData._nppHandle), TRUE);
}

void ProgressDlg::SetInfo(const wchar_t* info)
{
	_info = info ? info : L"";
	if (_label) gtk_label_set_text(GTK_LABEL(_label), u8(_info).c_str());
}

void ProgressDlg::Show() const
{
	if (_win) gtk_widget_show_all(_win);
}

void ProgressDlg::ThrowIfCancelled() const
{
	if (_cancelled.load()) throw std::runtime_error(ProgressDlg::cCancelledCause);
}

unsigned ProgressDlg::NextPhase()
{
	ThrowIfCancelled();
	if (_phase + 1 < _countof(cPhases)) {
		_phasePosOffset = cPhases[_phase++];
		_phaseRange = cPhases[_phase] - _phasePosOffset;
		_max = _phaseRange;
		_count = 0;
		if (_phasePosOffset > _pos) _pos = _phasePosOffset;
	} else {
		_pos = cPhases[_countof(cPhases) - 1];
	}
	pump();
	return _phase + 1;
}

void ProgressDlg::SetMaxCount(intptr_t max, unsigned phase)
{
	ThrowIfCancelled();
	if (phase == 0 || phase - 1 == _phase) {
		_max = max;
		_count = 0;
	}
}

void ProgressDlg::SetCount(intptr_t cnt, unsigned phase)
{
	ThrowIfCancelled();
	if ((phase == 0 || phase - 1 == _phase) && _count < cnt && cnt <= _max) {
		_count = cnt;
		update();
	}
}

void ProgressDlg::Advance(intptr_t cnt, unsigned phase)
{
	ThrowIfCancelled();
	if (phase == 0 || phase - 1 == _phase) {
		_count += cnt;
		update();
	}
}

void ProgressDlg::update()
{
	const intptr_t max = _max;
	if (max <= 0) return;
	const unsigned newPos = static_cast<unsigned>(((_count * _phaseRange) / max) + _phasePosOffset);
	if (newPos > _pos) _pos = newPos;
	pump();
}

void ProgressDlg::pump()
{
	if (!on_main_thread()) return;
	const gint64 now = g_get_monotonic_time();
	if (now - _lastPump < 50000) return;   // at most 20 times a second
	_lastPump = now;

	// shown only for comparisons that take a while, like the Windows version
	if (!_win && now - _startTime >= cInitialShowDelay_ms * 1000) {
		GtkWindow* parent = nppData._nppHandle ? GTK_WINDOW(nppData._nppHandle) : nullptr;
		_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
		gtk_window_set_title(GTK_WINDOW(_win), "ComparePlus");
		gtk_window_set_transient_for(GTK_WINDOW(_win), parent);
		gtk_window_set_modal(GTK_WINDOW(_win), TRUE);
		gtk_window_set_position(GTK_WINDOW(_win), GTK_WIN_POS_CENTER_ON_PARENT);
		gtk_window_set_resizable(GTK_WINDOW(_win), FALSE);
		gtk_window_set_deletable(GTK_WINDOW(_win), FALSE);
		GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
		gtk_container_set_border_width(GTK_CONTAINER(box), 12);
		_label = gtk_label_new(u8(_info).c_str());
		gtk_label_set_xalign(GTK_LABEL(_label), 0);
		_bar = gtk_progress_bar_new();
		gtk_widget_set_size_request(_bar, 320, -1);
		GtkWidget* cancel = gtk_button_new_with_mnemonic("_Cancel");
		gtk_widget_set_halign(cancel, GTK_ALIGN_CENTER);
		g_signal_connect(cancel, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
			static_cast<ProgressDlg*>(p)->_cancelled = true;
		}), this);
		g_signal_connect(_win, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer p) -> gboolean {
			if (e->keyval != GDK_KEY_Escape) return FALSE;
			static_cast<ProgressDlg*>(p)->_cancelled = true;
			return TRUE;
		}), this);
		gtk_box_pack_start(GTK_BOX(box), _label, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(box), _bar, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(box), cancel, FALSE, FALSE, 0);
		gtk_container_add(GTK_CONTAINER(_win), box);
		if (parent) gtk_widget_set_sensitive(GTK_WIDGET(parent), FALSE);
		gtk_widget_show_all(_win);
	}
	if (_bar) gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(_bar), std::min(1.0, _pos / 100.0));
	for (int i = 0; i < 50 && gtk_events_pending(); ++i) gtk_main_iteration_do(FALSE);
}
