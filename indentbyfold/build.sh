#!/bin/bash
# IndentByFold - auto indent based on the fold level (https://github.com/ffes/indentbyfold)
# The plugin only uses Scintilla/Notepad++ messages, so it builds from the upstream sources almost
# unchanged; its bundled copies of the Notepad++ headers are replaced by the SDK's current ones.
PLUGIN_NAME=IndentByFold
source "$(dirname "$0")/../common.sh"
PIN=2ebc630a63d47144b878d948cd1f89f5ba7d9126   # master after v0.7.3
VERSION=0.7.3

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }
fetch_source https://github.com/ffes/indentbyfold.git $PIN
prepare_work
cd "$WORK"

# use the SDK's (current) Notepad++ and Scintilla headers instead of the old bundled copies
for h in PluginInterface.h Notepad_plus_msgs.h menuCmdID.h Scintilla.h Sci_Position.h; do
	printf '#pragma once\n#include <%s>\n' "$h" > "NPP/$h"
done
cat > version_git.h <<EOF
#pragma once
#define VERSION_NUMBER_STR "$VERSION"
#define VERSION_NUMBER_WSTR L"$VERSION"
#define VERSION_GIT_STR "v$VERSION-${PIN:0:7}"
#define VERSION_GIT_WSTR L"v$VERSION-${PIN:0:7}"
EOF

compile obj IBFMenu.cpp IBFPlugin.cpp IndentByFold.cpp NppMessager.cpp NppPlugin.cpp NppPluginMenu.cpp SciMessager.cpp WaitCursor.cpp
DLLMAIN=1 link_plugin $PLUGIN_NAME "${OBJS[@]}"
