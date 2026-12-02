#!/bin/bash
# YAML Tools: a Notepad++ for Linux plugin (no upstream; written for this port), in linux/src:
#   yaml_doc   - YAML (libyaml) to JsonTools' JSON nodes, per "---" document, with positions
#   yaml_lint  - yamllint's default rules and messages (checked against yamllint, tests/)
#   k8s        - Kubernetes checks, schema download/cache, base64 fixes
#   yt_plugin  - menu, results panel, settings
# Shared with other plugins here: the JsonTools engine (JSON nodes, schema validator) and the
# YAML re-indenter from plugins/filetools/linux/src; libyaml 0.2.5 (MIT), statically linked.
# At run time, schema downloads use the curl command.
PLUGIN_NAME=YamlTools
source "$(dirname "$0")/../common.sh"
LIBYAML_PIN=2c891fc7a770e8ba2fec34fc6b545c672beb37e6      # libyaml 0.2.5 (as FileTools)
FILETOOLS_PIN=aaafd77cfc3b1339aa044801b5f079b97ecc0a54    # for yaml_tidy.h
VERSION=1.0
JT="$PLUGINS_ROOT/jsontools/linux/src"
FT="$PLUGINS_ROOT/filetools/linux/src"
SHARED=$(cat "$JT"/jnode.* "$JT"/json_parser.* "$JT"/schema_validator.* "$FT"/yaml_tidy.cpp | sha1sum | cut -d' ' -f1)
PIN="$LIBYAML_PIN $FILETOOLS_PIN $SHARED"

up_to_date $PLUGIN_NAME && { log "up to date"; exit 0; }

fetch_source https://github.com/yaml/libyaml.git $LIBYAML_PIN filetools-libyaml
LIBYAML=$SRC
fetch_source https://github.com/dm-utils/filetools.git $FILETOOLS_PIN filetools
FILETOOLS=$SRC

WORK="$WORK_ROOT/yamltools"
rm -rf "$WORK"
mkdir -p "$WORK"
YAML_DEFS="-DYAML_DECLARE_STATIC -DYAML_VERSION_MAJOR=0 -DYAML_VERSION_MINOR=2 -DYAML_VERSION_PATCH=5 -DYAML_VERSION_STRING=\"0.2.5\""
EXTRA_CFLAGS="-I$LIBYAML/include $YAML_DEFS -Wno-unused-value"
EXTRA_CXXFLAGS="-std=c++17 -I$LIBYAML/include -I$JT -I$FILETOOLS/src -DYAML_DECLARE_STATIC -DYAMLTOOLS_VERSION=\"$VERSION\""
compile "$WORK/obj" "$LIBYAML"/src/*.c \
	"$PLUGIN_DIR"/linux/src/yaml_doc.cpp "$PLUGIN_DIR"/linux/src/yaml_lint.cpp "$PLUGIN_DIR"/linux/src/k8s.cpp \
	"$PLUGIN_DIR"/linux/src/yt_plugin.cpp \
	"$JT"/jnode.cpp "$JT"/json_parser.cpp "$JT"/schema_validator.cpp "$FT"/yaml_tidy.cpp
for o in "${OBJS[@]}"; do [ -f "$o" ] || { log "compile failed: $o"; exit 1; }; done
link_plugin $PLUGIN_NAME "${OBJS[@]}"
