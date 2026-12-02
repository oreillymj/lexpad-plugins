// JsonTools for Notepad++ for Linux: JSON to YAML.
// Block-style YAML that reads back as the same JSON with any YAML 1.1 or 1.2 parser:
// strings that would otherwise be read as another type (true, no, null, ~, 1e3, 0x1F, 012,
// .inf, 2001-12-14, 1:20, ...) or that contain YAML syntax are quoted, multi-line strings
// become literal block scalars (|, |-, |+), and keys keep their order.
// (JsonTools' own YamlDumper leaves such strings unquoted and mis-escapes tabs; this replaces it.)
#pragma once

#include "jnode.h"
#include <string>

namespace jt {

std::string dumpYaml(const JNode& json, int indent = 2, const std::string& eol = "\n");

}  // namespace jt
