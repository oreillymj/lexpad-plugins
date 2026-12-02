// HTML Tag for Notepad++ for Linux: Win32 pieces upstream uses that the plugin SDK's stand-ins
// don't provide (included before every source file).
#pragma once
#include <windows.h>
#include <algorithm>
#include <cerrno>
#include <gdk/gdk.h>

#ifndef SMTO_NORMAL
#define SMTO_NORMAL 0
#endif
#ifndef MB_ERR_INVALID_CHARS
#define MB_ERR_INVALID_CHARS 0x08
#endif
#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x80
#endif
#ifndef ERROR_SUCCESS
#define ERROR_SUCCESS 0L
#endif
#ifndef ERROR_MOD_NOT_FOUND
#define ERROR_MOD_NOT_FOUND 126L
#endif

// a direct call: the editor's message handler runs in the caller's (GTK main) thread
static inline LRESULT SendMessageTimeoutW(HWND h, UINT msg, WPARAM w, LPARAM l, UINT, UINT, DWORD_PTR* result)
{
	LRESULT r = SendMessageW(h, msg, w, l);
	if (result) *result = (DWORD_PTR)r;
	return 1;
}

static inline DWORD htmltag_last_error = 0;
static inline void SetLastError(DWORD e) { htmltag_last_error = e; }
static inline DWORD GetLastError() { return htmltag_last_error; }

static inline BOOL MessageBeep(UINT)
{
	if (GdkDisplay* d = gdk_display_get_default()) gdk_display_beep(d);
	return TRUE;
}
