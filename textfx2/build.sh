#!/bin/bash
# TextFX2 (https://github.com/rainman74/npptextfx2), the maintained fork of TextFX by Chris Severance.
# Unchanged upstream: all the text tools (quotes/escapes, case conversion, Viz show/hide and
# copy/paste, fill down, re-indent, line up, wrap, sort, number/hex/EBCDIC conversions, URI/HTML
# encoding, base64/UU decode, line numbers, word count, date/time insertion...).
# Linux replacements (linux/): PluginInterface.h on the SDK headers; clipboard (GTK, UTF-8 text),
# memory handles, date/time, Caps Lock state and the ANSI ("A") Win32 calls on UTF-8; the menu is
# arranged into the TextFX Characters/Quick/Viz/Edit/Convert/Tools/Insert/Settings submenus with
# NPPM_LINUX_MENUITEM; the settings file is <plugins config>/TextFX2.ini.
# patches/: Linux glue in NPPTextFX.cpp (menu, folders, settings saved at shutdown, va_copy,
# "TextFX" menu name); the Win32-only Find/Replace dialog is left out (Notepad++ has its own);
# case conversion uses the C library's Unicode functions instead of Windows 9x tables.
# "Viz Copy-Cut always converts to CRLF" is off by default (Linux line endings).
# Added on Linux (linux/SRC/tfx_encode.cpp, patch 05): Tools > UUencode (as `uuencode FILE NAME`) and
# Tools > Base64 Encode... (base64encode.org options; output as the `base64` command).
# Not available on Linux: the options that need Windows window subclassing (capture Ctrl-C/X/V,
# Ctrl-D also duplicates marked text) and moving the quick menus to the menu bar.
PLUGIN_NAME=TextFX2
source "$(dirname "$0")/../common.sh"
PIN=71ec1ead277ef311ed3216df3c1ce19ea4985518          # master, 2026-02-24

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/rainman74/npptextfx2.git $PIN
prepare_work
cd "$WORK"
ln -sfn MINILZO minilzo          # the sources use both spellings (Windows file systems ignore case)
cd SRC
ln -sfn NPPSRC nppsrc
ln -sfn Poppad poppad
ln -sfn CapsTables.H CapsTables.h
rm -f Scintilla.h Sci_Position.h Notepad_plus_msgs.h   # the SDK's current ones are used

# NPPDEBUG=0: the release menu (upstream's default build also shows experimental debug items)
EXTRA_CXXFLAGS="-I. -include linux_prelude.h -DNPP_UNICODE -DNPPDEBUG=0 -fpermissive -Wno-sign-compare -Wno-unused-variable \
	-Wno-unused-function -Wno-parentheses -Wno-format -Wno-unused-but-set-variable -Wno-misleading-indentation -Wno-narrowing \
	-Wno-char-subscripts -Wno-unused-value -Wno-pointer-arith -Wno-format-security -Wno-write-strings -Wno-address \
	-Wno-stringop-overread -Wno-class-memaccess -Wno-int-to-pointer-cast"
compile obj NPPTextFX.cpp TransformsA.cpp TransformsW.cpp CapsTables.cpp MicroXML/MicroXML.cpp Scintilla/UniConversion.cpp \
	../MINILZO/minilzo.cpp tfx_linux.cpp tfx_encode.cpp
DLLMAIN=1 link_plugin $PLUGIN_NAME "${OBJS[@]}"
