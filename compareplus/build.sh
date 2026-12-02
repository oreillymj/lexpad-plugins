#!/bin/bash
# ComparePlus (https://github.com/pnedev/comparePlus) by Pavel Nedev.
# Unchanged upstream: the compare engine (histogram/Myers diff, moves, sub-line and character
# diffs, ignore options and regex), navigation, alignment, markers, patch generation/apply,
# selections/clipboard compare, settings and the multithreaded progress handling.
# Linux replacements (linux/): GTK Compare Options, Visual Filters, Settings, Git commit and About
# dialogs, the progress dialog, the docked Navigation bar (cairo), clipboard and file dialogs.
# patches/: Windows-only helpers in Tools.cpp are compiled out; the patch files are opened with
# UTF-8 paths; Git and SVN diff load the system libgit2 / libsqlite3 instead of bundled DLLs.
# Not built: the toolbar icons (this editor has no plugin toolbar).
PLUGIN_NAME=ComparePlus
source "$(dirname "$0")/../common.sh"
PIN=f85bbb70fffa998146169807c4b396c2bdb449ba          # main after v2.0.2 (plugin version 3.0.0)

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/pnedev/comparePlus.git $PIN
prepare_work
cd "$WORK/src"

# Win32 dialog code replaced by the GTK overlay, and Notepad++ API headers taken from the SDK
rm -f SettingsDlg/ColorCombo.* AboutDlg/URLCtrl.* NppAPI/PluginInterface.h NppAPI/Notepad_plus_msgs.h \
	NppAPI/menuCmdID.h NppAPI/Scintilla.h NppAPI/Sci_Position.h
rm -rf NppAPI/DockingFeature mingw-std-threads

INC="-I. -IEngine -IIcons -IAboutDlg -ICompareOptionsDlg -IGitCommitDlg -ILibGit2 -INavDlg -IProgressDlg -ISettingsDlg \
	-ISQLite -IVisualFiltersDlg -INppAPI -Iboost_regex/include -Inlohmann"
PLUGIN_CXXFLAGS="${PLUGIN_CXXFLAGS/-std=c++17/-std=c++20}"
EXTRA_CXXFLAGS="$INC -include linux_prelude.h -DBOOST_REGEX_STANDALONE -DMULTITHREAD -Wno-sign-compare \
	-Wno-unused-variable -Wno-unused-function -Wno-parentheses -Wno-reorder"
compile obj Compare.cpp NppHelpers.cpp Strings.cpp UserSettings.cpp LibHelpers.cpp Tools.cpp ToolsLinux.cpp \
	Engine/Engine.cpp LibGit2/LibGit2Helper.cpp SQLite/SqliteHelper.cpp \
	AboutDlg/AboutDialog.cpp CompareOptionsDlg/CompareOptionsDialog.cpp GitCommitDlg/GitCommitDialog.cpp \
	NavDlg/NavDialog.cpp ProgressDlg/ProgressDlg.cpp SettingsDlg/SettingsDialog.cpp \
	VisualFiltersDlg/VisualFiltersDialog.cpp
DLLMAIN=1 link_plugin $PLUGIN_NAME "${OBJS[@]}"
install -m644 ../Help.md "$OUT_ROOT/$PLUGIN_NAME/Help.md"
