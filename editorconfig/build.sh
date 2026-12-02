#!/bin/bash
# EditorConfig plugin (https://github.com/editorconfig/editorconfig-notepad-plus-plus)
# with EditorConfig C Core (https://github.com/editorconfig/editorconfig-core-c), linked statically.
# Linux changes: GTK About dialog (linux/src/DlgAbout.cpp), no Win32 window centring (patches/).
# Build needs: cmake, libpcre2-dev (pcre2-devel). Runtime: libpcre2-8.
PLUGIN_NAME=EditorConfig
source "$(dirname "$0")/../common.sh"
PIN=136337da8c028a8bedec07285622b154ef1896c1        # master after v0.4.0
CORE_PIN=e082c947e7f7b14240195d55c060a6e1eda1b0a1   # editorconfig-core-c v0.12.9
VERSION=0.4.0
PIN="$PIN $CORE_PIN"

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

# EditorConfig C Core -> static, position-independent library
fetch_source https://github.com/editorconfig/editorconfig-core-c.git $CORE_PIN editorconfig-core-c
CORE_SRC=$SRC
CORE_BUILD="$WORK_ROOT/editorconfig-core-c"
if [ ! -f "$CORE_BUILD/lib/libeditorconfig_static.a" ] || [ "$(cat "$CORE_BUILD/.pin" 2>/dev/null)" != "$CORE_PIN" ]; then
	log "building EditorConfig C Core"
	rm -rf "$CORE_BUILD"
	cmake -S "$CORE_SRC" -B "$CORE_BUILD" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
		-DBUILD_DOCUMENTATION=OFF -DBUILD_TESTING=OFF -DCMAKE_C_FLAGS="-fvisibility=hidden" >/dev/null
	cmake --build "$CORE_BUILD" --target editorconfig_static -j "$JOBS" >/dev/null
	echo "$CORE_PIN" > "$CORE_BUILD/.pin"
fi
CORE_LIB=$(find "$CORE_BUILD" -name libeditorconfig_static.a | head -1)

fetch_source https://github.com/editorconfig/editorconfig-notepad-plus-plus.git ${PIN%% *}
prepare_work
cd "$WORK/src"

# the plugin's own copies of the Notepad++/Scintilla headers -> the SDK's current ones
printf '#pragma once\n#include <PluginInterface.h>\n' > PluginInterface.hpp
printf '#pragma once\n#include <Notepad_plus_msgs.h>\n' > Notepad_plus_msgs.hpp
printf '#pragma once\n#include <Scintilla.h>\n' > Scintilla.hpp
printf '#pragma once\n#include <Sci_Position.h>\n' > Sci_Position.hpp
printf '#pragma once\n#include <menuCmdID.h>\n' > menuCmdID.hpp

# -include memory: MSVC pulls in <memory> (std::unique_ptr) indirectly; GCC doesn't
EXTRA_CXXFLAGS="-include memory -I$CORE_SRC/include -I$CORE_BUILD/include -DEC_PLUGIN_VERSION=\"$VERSION\""
compile obj NppPluginEditorConfig.cpp PluginDefinition.cpp DlgAbout.cpp
EXTRA_LIBS="$CORE_LIB $(pkg-config --libs libpcre2-8)" DLLMAIN=1 link_plugin $PLUGIN_NAME "${OBJS[@]}"
