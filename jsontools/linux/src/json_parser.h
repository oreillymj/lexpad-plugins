// JsonTools for Notepad++ for Linux: lenient JSON / JSON5 / JSON Lines parser with lint.
// Reimplements JsonTools' JsonParser (Apache-2.0): the same tolerated extensions, severities
// and messages. Positions are byte offsets in the UTF-8 text (= Scintilla positions).
#pragma once

#include "jnode.h"
#include <string>
#include <vector>

namespace jt {

// lint severities, least to most severe (upstream's LoggerLevel / JsonLintType prefixes)
enum class Severity { STRICT = 0, OK = 1, NAN_INF = 2, JSONC = 3, JSON5 = 4, BAD = 5, FATAL = 6 };
const char* severityName(Severity s);

struct Lint {
	std::string message;
	int64_t pos;          // where the parser was when it found the problem
	Severity severity;
	char curChar = 0;     // the character the problem is about
};

struct ParserOptions {
	Severity loggerLevel = Severity::NAN_INF;   // lint at or below this level is not reported
	bool allowNanInf = true;                    // parse NaN/Infinity (always reported as NAN_INF lint)
	bool allowDuplicateKeysLint = true;
	bool rememberComments = false;
};

struct Comment {
	std::string content;
	bool isMultiline;
	int64_t pos;
};

struct ParseResult {
	JP json;                     // never null: what was parsed (partial if fatal, a JSON null if nothing)
	std::vector<Lint> lint;
	std::vector<Comment> comments;
	bool fatal = false;
	Severity worst = Severity::STRICT;
	int64_t endPos = 0;          // byte offset just past the parsed document
};

// Parses one document; trailing non-whitespace is reported (BAD) unless stopAtEnd is false
ParseResult parseJson(const std::string& text, const ParserOptions& opts = ParserOptions(), int64_t startPos = 0);
// One JSON document per line -> array
ParseResult parseJsonLines(const std::string& text, const ParserOptions& opts = ParserOptions());

// Formats `n` keeping the comments remembered by the parser (upstream's "remember_comments"):
// Minimal/Compact put all the comments first, then the JSON on one line; Google/Whitesmith use
// Google style, PPrint uses PPrint style, each comment on its own line before the element that
// followed it in the original text.
std::string formatWithComments(const JNode& n, std::vector<Comment> comments, const FormatOptions& o);

}  // namespace jt
