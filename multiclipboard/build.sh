#!/bin/bash
# MultiClipboard for Notepad++ for Linux. Upstream (LoonyChewy's MultiClipboard 2.1 unicode,
# https://sourceforge.net/projects/npp-plugins/files/MultiClipboard/, GPL v2+) is built on Win32
# list/edit controls, window subclassing and OLE drag and drop, so it is reimplemented in GTK in
# linux/src/mc_plugin.cpp with the same commands, shortcuts, options (and option names in its
# settings file) and behaviour. Nothing is fetched; PIN records the upstream release followed.
PLUGIN_NAME=MultiClipboard
source "$(dirname "$0")/../common.sh"
PIN="MultiClipboard_2.1_unicode_src.zip"
VERSION=2.1

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

WORK="$WORK_ROOT/multiclipboard"
rm -rf "$WORK"
mkdir -p "$WORK"
cd "$PLUGIN_DIR/linux/src"
EXTRA_CXXFLAGS="-std=c++17 -DMULTICLIPBOARD_VERSION=\"$VERSION\""
compile "$WORK/obj" mc_plugin.cpp
for o in "${OBJS[@]}"; do [ -f "$o" ] || { log "compile failed: $o"; exit 1; }; done
link_plugin $PLUGIN_NAME "${OBJS[@]}"
