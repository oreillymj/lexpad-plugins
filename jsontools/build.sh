#!/bin/bash
# JsonTools (https://github.com/molsonkiko/JsonToolsNppPlugin) for Notepad++ for Linux.
# Upstream is a C# (.NET Framework) plugin, so it is reimplemented in C++ here (linux/src):
#   jnode, json_parser, remespath(_functions), schema_validator, tabularizer, yaml_dump: the JSON
#     engine, checked against upstream's own unit tests (tests/, see tests/README.md);
#   jt_plugin, jt_panels, jt_dialogs: the Notepad++ menu, the docked tree viewer and error list,
#     and the GTK dialogs.
# Nothing is fetched to build it; PIN records the upstream commit the port follows.
PLUGIN_NAME=JsonTools
source "$(dirname "$0")/../common.sh"
PIN=aca51ea651948a9429317f1cf130693e3c8ae542        # upstream main, v8.4 era
VERSION=8.4

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

WORK="$WORK_ROOT/jsontools"
rm -rf "$WORK"
mkdir -p "$WORK"
cd "$PLUGIN_DIR/linux/src"
EXTRA_CXXFLAGS="-std=c++17 -DJSONTOOLS_VERSION=\"$VERSION\""
compile "$WORK/obj" jnode.cpp json_parser.cpp remespath.cpp remespath_functions.cpp schema_validator.cpp \
	tabularizer.cpp yaml_dump.cpp jt_plugin.cpp jt_panels.cpp jt_dialogs.cpp
for o in "${OBJS[@]}"; do [ -f "$o" ] || { log "compile failed: $o"; exit 1; }; done
link_plugin $PLUGIN_NAME "${OBJS[@]}"
