#!/bin/bash
# FingerText (https://github.com/erinata/FingerText, MIT) for Notepad++ for Linux: tab-triggered
# snippets with hotspots, the SnippetDock, snippet insertion dialog and .ftd import/export.
# Upstream's engine (PluginDefinition.cpp, config, DuckEval, its bundled SQLite) is built as it
# is against the Win32 stand-ins (the SDK in notepad-plus-plus linux/sdk), with patches/ for the Linux differences; linux/
# replaces the Win32 dialogs (SnippetDock, insertion, settings) with GTK ones of the same
# interface, and adds the Win32 pieces the engine uses that the stand-ins lack.
PLUGIN_NAME=FingerText
source "$(dirname "$0")/../common.sh"
PIN=e5de66e10568c539cdc891251e3c2e96d916f05e        # 0.5.60
VERSION=0.5.60

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/erinata/FingerText.git $PIN
prepare_work
cd "$WORK"
# upstream's own copies of the Notepad++ plugin headers: the SDK's are used
rm -f PluginInterface.h NppApi/Notepad_plus_msgs.h NppApi/Scintilla.h NppApi/menuCmdID.h DialogFeatures/Docking.h
INC="-I. -IConfig -IDialogs -IDialogFeatures -IDuckEval -INppApi -IUtils -ISqlite3 -Ilinux"
EXTRA_CXXFLAGS="-std=c++17 -include linux/fingertext_linux.h $INC -DFINGERTEXT_LINUX_VERSION=\"$VERSION\" -fpermissive -Wno-unused-variable -Wno-unused-but-set-variable -Wno-sign-compare -Wno-parentheses -Wno-switch -Wno-unused-function -Wno-narrowing -Wno-misleading-indentation"
EXTRA_CFLAGS="-DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -Wno-unused-but-set-variable -Wno-cast-function-type"
DLLMAIN=1
compile "$WORK/obj" Sqlite3/sqlite3.c PluginDefinition.cpp DllMain.cpp Config/PluginConfig.cpp DuckEval/DuckEval.cpp \
	NppApi/NppApiHelpers.cpp Utils/ConversionUtils.cpp Utils/StringUtils.cpp Utils/DebugUtils.cpp \
	linux/ft_dialogs.cpp linux/ft_win32.cpp
for o in "${OBJS[@]}"; do [ -f "$o" ] || { log "compile failed: $o"; exit 1; }; done
link_plugin $PLUGIN_NAME "${OBJS[@]}"
# the default snippet package (Plugins > FingerText > Install Default Snippet Package)
install -m644 "$WORK/DefaultSnippetPackage/Default_Snippet_Package-0.2.0.ftd" "$OUT_ROOT/$PLUGIN_NAME/"
