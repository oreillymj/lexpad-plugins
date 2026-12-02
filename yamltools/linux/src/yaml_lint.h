// YAML Tools for Notepad++ for Linux: a YAML linter with yamllint's default rules and messages
// (https://github.com/adrienverge/yamllint, "default" configuration): anchors, braces, brackets,
// colons, commas, comments, comments-indentation, document-start, empty-lines, hyphens,
// indentation, key-duplicates, line-length, new-line-at-end-of-file, new-lines,
// trailing-spaces, truthy. Each rule can be switched off; the numbers can be changed.
#pragma once

#include "yaml_doc.h"
#include <string>
#include <vector>

namespace yt {

struct LintConfig {
	bool anchors = true;
	bool braces = true, brackets = true, colons = true, commas = true, hyphens = true;
	bool comments = true;               // warning
	bool commentsIndentation = true;    // warning
	bool documentStart = true;          // warning: the first document must start with "---"
	bool emptyLines = true;
	int emptyLinesMax = 2;
	bool indentation = true;
	int indentSpaces = 0;               // 0 = consistent (whatever the file uses first)
	bool indentSequences = true;        // "key:" / "  - item"
	bool keyDuplicates = true;
	bool lineLength = true;
	int lineLengthMax = 80;
	bool newLineAtEndOfFile = true;
	bool newLinesUnix = true;
	bool trailingSpaces = true;
	bool truthy = true;                 // warning
};

// lint problems, sorted by position (documents are numbered from the stream)
std::vector<Problem> lintYaml(const std::string& text, const LintConfig& cfg, const YamlStream& stream);

}  // namespace yt
