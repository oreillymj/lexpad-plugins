#!/bin/bash
# XML Tools (https://github.com/morbac/xmltools) by Nicolas Crittin, with libxml2 and libxslt
# linked statically (symbols kept private to the plugin).
# Unchanged upstream: the QuickXml / SimpleXml / StringXml pretty-print and linearize engines,
# current XPath at the caret (menu and status bar), comment/uncomment, escape/unescape, tag
# auto-close, auto XML type, errors as annotations with first/previous/next/last navigation,
# settings file.
# Linux replacements (linux/): the MSXML backend becomes LibXml2Wrapper (syntax check, DTD/XSD
# validation, XPath 1.0 evaluation, XSLT 1.0 + EXSLT); the MFC dialogs become GTK dialogs
# (XPath evaluator, XSL transformation, schema selection, error list, options, about, debug log);
# Report/Debug/plugin glue without MFC/COM. Not built: toolbar icons (no plugin toolbar here).
# Build needs: cmake. Runtime: nothing beyond the editor's own libraries.
PLUGIN_NAME=XMLTools
source "$(dirname "$0")/../common.sh"
PIN=771a82c1fc7c3684e112d5b327d1d89b870c1078          # master, 2026-10-04 (version 3.1.1.14 beta)
LIBXML2_PIN=d23960a130c5bb82779c9405fbbf85e65fb3c57c  # libxml2 v2.14.6
LIBXSLT_PIN=35323d6a15f6e63c9919ddbc0abe64c90a0dd88a  # libxslt v1.1.45
PIN="$PIN $LIBXML2_PIN $LIBXSLT_PIN"

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

# libxml2 + libxslt -> static, position-independent libraries in $XML_PREFIX
XML_PREFIX="$WORK_ROOT/xmltools-libs"
if [ "$(cat "$XML_PREFIX/.pin" 2>/dev/null)" != "$LIBXML2_PIN $LIBXSLT_PIN" ]; then
	fetch_source https://gitlab.gnome.org/GNOME/libxml2.git $LIBXML2_PIN xmltools-libxml2
	LIBXML2_SRC=$SRC
	fetch_source https://gitlab.gnome.org/GNOME/libxslt.git $LIBXSLT_PIN xmltools-libxslt
	LIBXSLT_SRC=$SRC
	rm -rf "$XML_PREFIX" "$WORK_ROOT/xmltools-libxml2-build" "$WORK_ROOT/xmltools-libxslt-build"
	COMMON_CMAKE="-DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF \
		-DCMAKE_C_FLAGS=-fvisibility=hidden -DCMAKE_INSTALL_PREFIX=$XML_PREFIX -DCMAKE_INSTALL_LIBDIR=lib"
	log "building libxml2"
	cmake -S "$LIBXML2_SRC" -B "$WORK_ROOT/xmltools-libxml2-build" $COMMON_CMAKE \
		-DLIBXML2_WITH_PYTHON=OFF -DLIBXML2_WITH_ZLIB=OFF -DLIBXML2_WITH_LZMA=OFF -DLIBXML2_WITH_ICU=OFF \
		-DLIBXML2_WITH_ICONV=ON -DLIBXML2_WITH_TESTS=OFF -DLIBXML2_WITH_PROGRAMS=OFF >/dev/null
	cmake --build "$WORK_ROOT/xmltools-libxml2-build" -j "$JOBS" >/dev/null
	cmake --install "$WORK_ROOT/xmltools-libxml2-build" >/dev/null
	log "building libxslt"
	cmake -S "$LIBXSLT_SRC" -B "$WORK_ROOT/xmltools-libxslt-build" $COMMON_CMAKE \
		-DCMAKE_PREFIX_PATH="$XML_PREFIX" -DLIBXSLT_WITH_PYTHON=OFF -DLIBXSLT_WITH_PROGRAMS=OFF \
		-DLIBXSLT_WITH_TESTS=OFF -DLIBXSLT_WITH_CRYPTO=OFF -DLIBXSLT_WITH_PROFILER=OFF >/dev/null
	cmake --build "$WORK_ROOT/xmltools-libxslt-build" -j "$JOBS" >/dev/null
	cmake --install "$WORK_ROOT/xmltools-libxslt-build" >/dev/null
	echo "$LIBXML2_PIN $LIBXSLT_PIN" > "$XML_PREFIX/.pin"
fi

fetch_source https://github.com/morbac/xmltools.git ${PIN%% *}
prepare_work
cd "$WORK"
printf '#pragma once
#include "StdAfx.h"
' > stdAfx.h   # ToolsEditor.cpp spells it this way

# MFC/MSXML sources replaced by the overlay are removed so nothing picks them up by accident
rm -f CMyPropertyGridCtrl.* MSXMLHelper.cpp MSXMLWrapper.cpp DebugDlg.* HowtoUseDlg.* InputDlg.* StdAfx.cpp
# the plugin's own copies of the Notepad++/Scintilla headers -> the SDK's current ones
rm -f PluginInterface.h Notepad_plus_msgs.h menuCmdID.h Scintilla.h Sci_Position.h

INC="-I. -IQuickXmlLib/QuickXml/src -ISimpleXmlLib/SimpleXml/src -IStringXmlLib/StringXml/src"
# the bundled libxml2/libxslt headers, ahead of a system copy that GTK's flags may point to
EXTRA_INCLUDES="-I$XML_PREFIX/include/libxml2 -I$XML_PREFIX/include"
EXTRA_CXXFLAGS="$INC -include linux_prelude.h -DLIBXML_STATIC -DLIBXSLT_STATIC -DLIBEXSLT_STATIC \
	-Wno-sign-compare -Wno-unused-variable -Wno-conversion-null -Wno-format -Wno-reorder -Wno-parentheses \
	-Wno-unused-but-set-variable -Wno-misleading-indentation"
compile obj XMLTools.cpp Config.cpp Debug.cpp Report.cpp nppHelpers.cpp nppMenu.cpp \
	ToolsComment.cpp ToolsConvert.cpp ToolsEditor.cpp ToolsErrors.cpp ToolsPrettyPrintFast.cpp \
	ToolsXLSTransform.cpp ToolsXmlValidate.cpp ToolsXPath.cpp \
	LibXml2Wrapper.cpp GtkDialogs.cpp \
	QuickXmlLib/QuickXml/src/*.cpp SimpleXmlLib/SimpleXml/src/*.cpp StringXmlLib/StringXml/src/*.cpp
# --exclude-libs: libxml2/libxslt symbols stay private, so a system libxml2 loaded by something
# else in the process can neither clash with nor replace the plugin's copy
EXTRA_LIBS="$XML_PREFIX/lib/libexslt.a $XML_PREFIX/lib/libxslt.a $XML_PREFIX/lib/libxml2.a -lm -Wl,--exclude-libs,ALL" \
	link_plugin $PLUGIN_NAME "${OBJS[@]}"
