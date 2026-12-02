// YAML Tools for Notepad++ for Linux: loading YAML (libyaml) into JsonTools' JSON nodes.
// Each document of a multi-document stream ("---" separated) is loaded separately, with byte
// positions for every node, so problems can be reported per document and per line.
// Plain scalars are resolved like Kubernetes' YAML library (YAML 1.1 rules, as go-yaml v2):
// yes/no/on/off are booleans, 0777 is octal, ~ is null.
#pragma once

#include "jnode.h"
#include <map>
#include <string>
#include <vector>

namespace yt {

using jt::JP;
using jt::JNode;

// one reported problem
struct Problem {
	int doc = 0;           // 1-based document number (0 = the whole file)
	int line = 0;          // 1-based
	int col = 0;           // 1-based
	std::string level;     // "error", "warning" or "info"
	std::string rule;      // e.g. "syntax", "trailing-spaces", "k8s-name", "schema"
	std::string message;
	size_t pos = 0;        // byte offset in the file
};

// where a scalar is in the text (for in-place fixes)
struct ScalarSpan {
	size_t start = 0, end = 0;   // byte range of the scalar's text in the file, quotes/indicators included
	int style = 0;               // libyaml's yaml_scalar_style_t
	int line = 0, col = 0;       // 1-based start
};

struct YamlDocument {
	int index = 0;               // 1-based
	JP root;                     // null node for an empty document
	bool explicitStart = false;  // began with "---"
	size_t startPos = 0, endPos = 0;
	int startLine = 1;
	std::map<const JNode*, ScalarSpan> scalars;
	std::map<const JNode*, std::pair<int, int>> keyLines;   // a mapping value -> line/col of its key
};

struct YamlStream {
	std::vector<YamlDocument> docs;
	bool syntaxError = false;
	Problem error;               // the syntax error (rule "syntax")
};

// line/column <-> byte offsets of a text (libyaml's columns count characters)
class LineIndex {
public:
	explicit LineIndex(const std::string& text);
	size_t offset(int line0, int col0) const;   // 0-based line and character column
	int lineOf(size_t pos) const;               // 1-based
	int colOf(size_t pos) const;                // 1-based, in characters
	size_t lineStart(int line1) const;
	int lineCount() const { return (int)starts_.size(); }
private:
	const std::string& text_;
	std::vector<size_t> starts_;
};

YamlStream loadYaml(const std::string& text);

}  // namespace yt
