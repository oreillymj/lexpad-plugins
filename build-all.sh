#!/bin/bash
# Builds the Notepad++ for Linux plugins into <build>/plugins/<Name>/<Name>.so.
# usage: build-all.sh [plugin-dir-name ...]     (default: every <name>/build.sh)
# Each plugin's upstream source is fetched with git on first use (cached in <build>/plugins-src).
# Run from a notepad-plus-plus checkout's linux/plugins submodule (the editor's Makefile does), or
# set NPP_LINUX to that checkout's linux/ folder; see common.sh.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
cd "$HERE"

if [ $# -gt 0 ]; then names=("$@"); else
	names=()
	for b in */build.sh; do names+=("$(dirname "$b")"); done
fi

failed=()
for n in "${names[@]}"; do
	if [ ! -f "$n/build.sh" ]; then echo "no such plugin: $n" >&2; failed+=("$n"); continue; fi
	if ! bash "$n/build.sh"; then failed+=("$n"); fi
done

if [ ${#failed[@]} -gt 0 ]; then
	echo "plugin build FAILED: ${failed[*]}" >&2
	exit 1
fi
