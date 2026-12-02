#!/bin/bash
# Shared helpers for <name>/build.sh. Each build script:
#   1. fetch_source   - clones the plugin's upstream repository at a pinned commit (once, cached)
#   2. prepare_work   - copies it to a scratch tree, applies <name>/patches/*.patch and
#                       overlays <name>/linux/ (the GTK replacements for Win32 dialogs)
#   3. compiles the sources with $PLUGIN_CXXFLAGS and calls link_plugin <Name> <objects...>
# Output: <build>/plugins/<Name>/<Name>.so, the layout the editor loads from.
#
# The plugins build against the Notepad++ for Linux plugin SDK and Scintilla headers of a
# notepad-plus-plus checkout. As its linux/plugins submodule, this repository finds them itself;
# elsewhere, set NPP_LINUX to the checkout's linux/ folder. Environment:
#   NPP_LINUX       the notepad-plus-plus checkout's linux/ folder (default: the folder above this one)
#   NPP_BUILD       where build output goes (default: $NPP_LINUX/build)
#   NPP_PLUGIN_SRC  where upstream plugin sources are cached (default: $NPP_BUILD/plugins-src)
set -euo pipefail

PLUGIN_DIR=$(cd "$(dirname "${BASH_SOURCE[1]}")" && pwd)   # <plugins repo>/<name>
PLUGINS_ROOT=$(cd "$PLUGIN_DIR/.." && pwd)
NPP_LINUX=$(cd "${NPP_LINUX:-$PLUGINS_ROOT/..}" && pwd)
NPP_ROOT=$(cd "$NPP_LINUX/.." && pwd)
SDK="$NPP_LINUX/sdk"
SCI_INCLUDE="$NPP_ROOT/scintilla/include"
if [ ! -f "$SDK/include/npp_linux.h" ] || [ ! -f "$SCI_INCLUDE/Scintilla.h" ]; then
	echo "Notepad++ for Linux SDK not found in $NPP_LINUX: build from a notepad-plus-plus checkout" \
	     "(linux/plugins submodule), or set NPP_LINUX to its linux/ folder" >&2
	exit 1
fi
BUILD_ROOT=$(mkdir -p "${NPP_BUILD:-$NPP_LINUX/build}" && cd "${NPP_BUILD:-$NPP_LINUX/build}" && pwd)
SRC_CACHE="${NPP_PLUGIN_SRC:-$BUILD_ROOT/plugins-src}"     # upstream checkouts
WORK_ROOT="$BUILD_ROOT/plugins-work"
OUT_ROOT="$BUILD_ROOT/plugins"

# Windows code includes headers with any capitalisation (<Windows.h>, <CommCtrl.h>...). Those
# aliases are generated here rather than kept in the SDK, which may live on a case-insensitive disk.
CASE_INC="$WORK_ROOT/.sdk-case"
mkdir -p "$CASE_INC"
for alias in Windows.h:windows.h CommCtrl.h:commctrl.h ShlObj.h:shlobj.h Shlobj.h:shlobj.h TCHAR.H:tchar.h; do
	printf '#pragma once\n#include <%s>\n' "${alias#*:}" > "$CASE_INC/${alias%%:*}"
done

CC=${CC:-gcc}
CXX=${CXX:-g++}
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 2)}
GTK_CFLAGS=$(pkg-config --cflags gtk+-3.0)
GTK_LIBS=$(pkg-config --libs gtk+-3.0)
# -fvisibility=hidden: only the plugin interface functions (marked dllexport) are exported.
# The SDK include dir comes first so <windows.h> resolves to the Linux stand-in.
# INCLUDE_DEPRECATED_FEATURES: many plugins still use SCI_GETTEXTRANGE/Sci_TextRange, which
# Scintilla 5 still implements but only declares on request.
COMMON_FLAGS="-O2 -g -fPIC -fvisibility=hidden -DUNICODE -D_UNICODE -DNPP_LINUX -DINCLUDE_DEPRECATED_FEATURES -I$SDK/include -I$CASE_INC \
  -I$SCI_INCLUDE -DNPP_REAL_SCINTILLA_H=\"$SCI_INCLUDE/Scintilla.h\" \
  $GTK_CFLAGS -Wall -Wno-unused-parameter -Wno-unknown-pragmas"
PLUGIN_CFLAGS="$COMMON_FLAGS"
# -Wno-write-strings: Windows plugins routinely pass TEXT("...") literals to TCHAR* (MSVC allows it)
PLUGIN_CXXFLAGS="$COMMON_FLAGS -std=c++17 -fvisibility-inlines-hidden -Wno-write-strings"

log() { printf '[%s] %s\n' "$PLUGIN_NAME" "$*"; }

# fetch_source <git-url> <commit> [cache-name]  -> sets SRC to the cached checkout
# (cache-name defaults to the plugin's directory name; use another for extra libraries)
fetch_source() {
	local url=$1 commit=$2
	SRC="$SRC_CACHE/${3:-$(basename "$PLUGIN_DIR")}"
	if [ -d "$SRC/.git" ] && [ "$(git -C "$SRC" rev-parse HEAD 2>/dev/null)" = "$commit" ]; then
		return
	fi
	log "fetching $url @ ${commit:0:12}"
	rm -rf "$SRC"
	mkdir -p "$SRC"
	git -C "$SRC" init -q
	git -C "$SRC" remote add origin "$url"
	git -C "$SRC" fetch -q --depth 1 origin "$commit"
	git -C "$SRC" checkout -q FETCH_HEAD
	if [ -f "$SRC/.gitmodules" ] && [ "${FETCH_SUBMODULES:-0}" = 1 ]; then
		git -C "$SRC" submodule -q update --init --depth 1 --recursive
	fi
}

# prepare_work  -> sets WORK to a fresh copy with Linux patches and overlay applied
prepare_work() {
	WORK="$WORK_ROOT/$(basename "$PLUGIN_DIR")"
	rm -rf "$WORK"
	mkdir -p "$WORK"
	(cd "$SRC" && tar cf - --exclude=.git .) | (cd "$WORK" && tar xf -)
	# Windows sources often have CRLF line endings; patches are written against LF
	find "$WORK" -type f \( -name '*.c' -o -name '*.cpp' -o -name '*.cxx' -o -name '*.h' -o -name '*.hpp' \) -exec sed -i 's/\r$//' {} +
	if [ -d "$PLUGIN_DIR/patches" ]; then
		for p in "$PLUGIN_DIR"/patches/*.patch; do
			[ -e "$p" ] || continue
			log "applying $(basename "$p")"
			patch -s -d "$WORK" -p1 < "$p"
		done
	fi
	if [ -d "$PLUGIN_DIR/linux" ]; then
		cp -r "$PLUGIN_DIR/linux/." "$WORK/"
	fi
}

# up_to_date <Name>: true if the plugin was built from the same inputs before
up_to_date() {
	STAMP_FILE="$OUT_ROOT/$1/.inputs"
	STAMP=$( { echo "${PIN:-}"; cat "$PLUGIN_DIR/build.sh" "$PLUGINS_ROOT/common.sh"; \
		find "$PLUGIN_DIR" "$SDK" -type f -not -name build.sh | sort | xargs cat; } | sha1sum | cut -d' ' -f1)
	[ -f "$OUT_ROOT/$1/$1.so" ] && [ -f "$STAMP_FILE" ] && [ "$(cat "$STAMP_FILE")" = "$STAMP" ]
}

# compile <obj-dir> <sources...>  -> sets OBJS (compiled in parallel)
# EXTRA_INCLUDES (-I...) are searched before the SDK's and GTK's include directories;
# EXTRA_CXXFLAGS / EXTRA_CFLAGS come after the common flags.
compile() {
	local objdir=$1; shift
	mkdir -p "$objdir"
	OBJS=()
	local pids=() running=0 src obj
	for src in "$@"; do
		obj="$objdir/$(echo "$src" | sed 's#^\./##; s#/#_#g').o"
		OBJS+=("$obj")
		case "$src" in
			*.c) $CC ${EXTRA_INCLUDES:-} $PLUGIN_CFLAGS ${EXTRA_CFLAGS:-} -c "$src" -o "$obj" & ;;
			*) $CXX ${EXTRA_INCLUDES:-} $PLUGIN_CXXFLAGS ${EXTRA_CXXFLAGS:-} -c "$src" -o "$obj" & ;;
		esac
		pids+=($!)
		running=$((running + 1))
		if [ $running -ge "$JOBS" ]; then wait "${pids[0]}"; pids=("${pids[@]:1}"); running=$((running - 1)); fi
	done
	for p in "${pids[@]}"; do wait "$p"; done
}

# link_plugin <Name> <objects...>   (set DLLMAIN=1 if the plugin defines DllMain)
link_plugin() {
	local name=$1; shift
	local extra=()
	if [ "${DLLMAIN:-0}" = 1 ]; then
		$CXX $PLUGIN_CXXFLAGS -c "$SDK/src/dllmain.cpp" -o "$WORK/.npp_dllmain.o"
		extra+=("$WORK/.npp_dllmain.o")
	fi
	mkdir -p "$OUT_ROOT/$name"
	# Win32 stand-ins (SendMessageW, MessageBoxW...) are resolved from the editor at load time
	$CXX -shared -o "$OUT_ROOT/$name/$name.so" "$@" "${extra[@]}" ${EXTRA_LIBS:-} $GTK_LIBS -Wl,--as-needed
	echo "$STAMP" > "$OUT_ROOT/$name/.inputs"
	log "built $OUT_ROOT/$name/$name.so"
}
