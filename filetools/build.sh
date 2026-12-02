#!/bin/bash
# Datamodder File Tools (https://github.com/dm-utils/filetools) with libyaml 0.2.5.
# Unchanged upstream: YAML tidy, YAML/JSON conversion and validation, JSON and CSV tools, settings .ini.
# Linux replacements (linux/): GTK settings/About dialogs, Parquet via the duckdb program using GLib.
# Also from linux/: yaml_tidy.cpp (a rewritten YAML re-indenter: valid output for any indent step,
# sequences indented under their key, tabs to spaces, block and multi-line scalars moved intact) and
# json_reindent.cpp (re-indents JSON/JSONC keeping every token and comment); patch 03 adds
# YAML > Re-indent and JSON > Re-indent and makes Reindent / tidy pick JSON or YAML by language.
# patches/: the grouped submenus go through NPPM_LINUX_MENUITEM instead of the Win32 menu API;
# '/' path separators; the settings file lives in the editor's plugin config folder.
# Not built: the filetools.exe command-line tool (Windows-only).
PLUGIN_NAME=FileTools
source "$(dirname "$0")/../common.sh"
PIN=aaafd77cfc3b1339aa044801b5f079b97ecc0a54          # master, 2026-11-15: version 1.3.1.8 (after tag v1.3.1.7)
LIBYAML_PIN=2c891fc7a770e8ba2fec34fc6b545c672beb37e6  # libyaml 0.2.5 (the submodule's commit)
PIN="$PIN $LIBYAML_PIN"

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/yaml/libyaml.git $LIBYAML_PIN filetools-libyaml
LIBYAML=$SRC
fetch_source https://github.com/dm-utils/filetools.git ${PIN%% *}
prepare_work
cd "$WORK"
rm -rf vendor/libyaml
mkdir -p vendor/libyaml
(cd "$LIBYAML" && tar cf - --exclude=.git include src) | (cd vendor/libyaml && tar xf -)

YAML_FLAGS="-Ivendor -Ivendor/libyaml/include -DHAVE_CONFIG_H -DYAML_DECLARE_STATIC -DHAVE_LIBYAML"
EXTRA_CFLAGS="$YAML_FLAGS -Wno-unused-value"
EXTRA_CXXFLAGS="$YAML_FLAGS -Isrc"
compile obj src/dllmain.cpp src/settings_dialog.cpp src/settings_io.cpp src/yaml_tidy.cpp src/yaml_convert.cpp \
	src/json_tools.cpp src/json_reindent.cpp src/csv_tools.cpp src/parquet_tools.cpp vendor/libyaml/src/*.c
DLLMAIN=1 link_plugin $PLUGIN_NAME "${OBJS[@]}"
install -m644 src/help.txt "$OUT_ROOT/$PLUGIN_NAME/help.txt"
