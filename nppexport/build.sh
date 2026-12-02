#!/bin/bash
# NppExport (https://github.com/chcg/NPP_ExportPlugin, the maintained copy of the npp-plugins
# SourceForge project) for Notepad++ for Linux: exports the document or selection, with its
# syntax colours, to RTF or HTML files or to the clipboard.
# Upstream's exporters (HTMLExporter, RTFExporter, TXTExporter) are used as they are, with fixes
# in patches/; the Win32 parts (menu, save dialog, clipboard, font metrics) are replaced by
# linux/src/npp_export_linux.cpp (GTK).
PLUGIN_NAME=NppExport
source "$(dirname "$0")/../common.sh"
PIN=750cda485a16d48c3dec5b5b0b8a65f252a0b9d0        # v0.4.x
VERSION=0.4.0

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/chcg/NPP_ExportPlugin.git $PIN
prepare_work
cd "$WORK/src"
EXTRA_CXXFLAGS="-DNPPEXPORT_VERSION=\"$VERSION\""
compile "$WORK/obj" Exporter.cpp HTMLExporter.cpp RTFExporter.cpp TXTExporter.cpp npp_export_linux.cpp
for o in "${OBJS[@]}"; do [ -f "$o" ] || { log "compile failed: $o"; exit 1; }; done
link_plugin $PLUGIN_NAME "${OBJS[@]}"
