/*
 * ComparePlus for Notepad++ for Linux: compare progress window (GTK).
 * Same interface and phase arithmetic as ComparePlus's Win32 ProgressDlg
 * (Copyright (C) 2016-2026 Pavel Nedev, GPL-3.0-or-later).
 *
 * The comparison runs on the GTK main thread (as it does on the Notepad++ main thread on Windows,
 * where the progress window has its own thread). Progress calls made on the main thread let GTK
 * process pending events, so the window repaints and Cancel / Escape work; calls from the engine's
 * worker threads only update counters.
 */
#pragma once

#include <windows.h>
#include <atomic>
#include <memory>
#include <string>
#include <gtk/gtk.h>

class ProgressDlg;
using progress_ptr = std::shared_ptr<ProgressDlg>;

class ProgressDlg
{
public:
	static const std::string cCancelledCause;

	static progress_ptr& Open(const wchar_t* info = NULL);
	static progress_ptr& Get() { return Inst; }
	static void Close() { Inst.reset(); }

	~ProgressDlg();

	void SetInfo(const wchar_t* info);
	void Show() const;
	bool IsCancelled() const { return _cancelled.load(); }
	void ThrowIfCancelled() const;
	unsigned NextPhase();
	void SetMaxCount(intptr_t max, unsigned phase = 0);
	void SetCount(intptr_t cnt, unsigned phase = 0);
	void Advance(intptr_t cnt = 1, unsigned phase = 0);

private:
	static const int cInitialShowDelay_ms = 500;
	static const int cPhases[];
	static progress_ptr Inst;

	ProgressDlg();
	ProgressDlg(const ProgressDlg&) = delete;
	const ProgressDlg& operator=(const ProgressDlg&) = delete;

	void update();
	void pump();   // let GTK run (main thread only)

	GtkWidget* _win = nullptr;
	GtkWidget* _label = nullptr;
	GtkWidget* _bar = nullptr;
	std::wstring _info;
	gint64 _startTime = 0;
	gint64 _lastPump = 0;
	mutable std::atomic<bool> _cancelled {false};
	std::atomic<unsigned> _pos {0};

	unsigned _phase = 0;
	unsigned _phaseRange = 0;
	unsigned _phasePosOffset = 0;
	std::atomic<intptr_t> _max {0};
	std::atomic<intptr_t> _count {0};
};
