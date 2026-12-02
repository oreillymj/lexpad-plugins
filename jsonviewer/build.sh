#!/bin/bash
# JSON Viewer (https://github.com/NPP-JSONViewer/JSON-Viewer) with its RapidJSON fork.
# Unchanged upstream: JSON parsing/formatting (JsonHandler, RapidJsonHandler, TrackingStream),
# ScintillaEditor, Profile (settings .ini), ShortcutCommand, Define.h, dllmain, StringHelper.
# Linux replacements (linux/): the docked tree panel, tree control, settings and About dialogs in
# GTK, and file helpers. patches/: no toolbar icon, refresh the tree at start-up directly.
# Needs a C++23 compiler (std::expected, std::format): GCC 13 or newer.
PLUGIN_NAME=NppJsonViewer
source "$(dirname "$0")/../common.sh"
PIN=658abd8497b9b887cb5515d52519f723cbd177e4        # master, 2026-11-22 (v2.2.1)
RAPIDJSON_PIN=e6b5421a2c8291443ea50e6b62c5ed7014ac99e3
VERSION=2.2.1
PIN="$PIN $RAPIDJSON_PIN"

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/NPP-JSONViewer/rapidjson.git $RAPIDJSON_PIN jsonviewer-rapidjson
RAPIDJSON=$SRC
fetch_source https://github.com/NPP-JSONViewer/JSON-Viewer.git ${PIN%% *}
prepare_work
cd "$WORK/src"

# npp_include/* point at the plugin template's old headers: use the SDK's current ones instead
for h in PluginInterface.h Notepad_plus_msgs.h menuCmdID.h Scintilla.h Sci_Position.h; do
	printf '#pragma once\n#include <%s>\n' "$h" > "NppJsonViewer/npp_include/$h"
done

EXTRA_CXXFLAGS="-std=c++23 -INppJsonViewer -INppJsonViewer/npp_include -IUtilityLib -I$RAPIDJSON/include -DJSONVIEWER_VERSION=\"$VERSION\""
compile obj \
	NppJsonViewer/dllmain.cpp NppJsonViewer/NppJsonPlugin.cpp NppJsonViewer/ShortcutCommand.cpp \
	NppJsonViewer/JsonHandler.cpp NppJsonViewer/RapidJsonHandler.cpp NppJsonViewer/ScintillaEditor.cpp \
	NppJsonViewer/Profile.cpp NppJsonViewer/JsonViewDlg.cpp NppJsonViewer/TreeViewCtrl.cpp \
	NppJsonViewer/SettingsDlg.cpp NppJsonViewer/AboutDlg.cpp \
	UtilityLib/StringHelper.cpp UtilityLib/Utility.cpp
DLLMAIN=1 link_plugin $PLUGIN_NAME "${OBJS[@]}"
