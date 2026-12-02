#!/bin/bash
# HTML Tag (https://github.com/rdipardo/nppHTMLTag, MPL-2.0) for Notepad++ for Linux: tag
# jumping and selection, HTML entity and Unicode escape encoding/decoding, entity and emoji
# auto-completion. Upstream's C++ is built as it is against the Win32 stand-ins (the SDK in notepad-plus-plus linux/sdk);
# patches/ adapt the paths, and linux/ replaces the About dialog (GTK) and the menu-language
# lookup (the menus are English). SimpleIni (MIT, header-only) reads the entity lists.
PLUGIN_NAME=HTMLTag
source "$(dirname "$0")/../common.sh"
PIN=4bac411c58a4f37706681756b3d4623b44bf15a0         # 1.6.x
SIMPLEINI_PIN=09c21bda1dc1b578fa55f4a005d79b0afd481296 # v4.22
VERSION=1.6
PIN="$PIN $SIMPLEINI_PIN"

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/brofield/simpleini.git $SIMPLEINI_PIN htmltag-simpleini
SIMPLEINI=$SRC
fetch_source https://github.com/rdipardo/nppHTMLTag.git ${PIN%% *}
prepare_work
cd "$WORK/src"
EXTRA_CXXFLAGS="-std=c++20 -include htmltag_linux.h -I. -IForms -ILibNppPlugin -ILibNppPlugin/include -I$SIMPLEINI -DHTMLTAG_LINUX_VERSION=\"$VERSION\" -Wno-unused-variable -Wno-sign-compare"
DLLMAIN=1
compile "$WORK/obj" LibNppPlugin/include/SciTextObjects.cpp LibNppPlugin/include/TextConv.cpp LibNppPlugin/FuncArray.cpp \
	LibNppPlugin/PluginBase.cpp LibNppPlugin/LocalizedPlugin.cpp Forms/AboutDlg.cpp \
	TagFinder.cpp Entities.cpp Unicode.cpp HtmlTag.cpp prj/DllMain.cpp
for o in "${OBJS[@]}"; do [ -f "$o" ] || { log "compile failed: $o"; exit 1; }; done
link_plugin $PLUGIN_NAME "${OBJS[@]}"
# the entity and emoji lists (copied to the plugin config folder on first use, as on Windows)
install -m644 "$WORK/dat/HTMLTag-entities.ini" "$OUT_ROOT/$PLUGIN_NAME/"
