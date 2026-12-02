// Notepad++ for Linux: a replacement for Datamodder File Tools' yaml_tidy.cpp (same interface,
// yaml_tidy.h). Re-indents block-style YAML so that it is valid and consistently indented:
//   - indentation tabs become spaces (a tab advances to the next multiple of tab_width)
//   - every nesting level is indent_step deeper than its parent
//   - "- " sequence entries are normalised to one space after the dash, and the keys of a
//     mapping inside an entry line up with its first key ("- name: x" / "  image: y"), which
//     upstream's version broke with indent steps other than 2
//   - the bodies of block scalars (key: |, key: >) move with their key; their own relative
//     indentation and content are kept, and indentation tabs in them become spaces too
//   - trailing whitespace is stripped (except inside block scalars), runs of blank lines
//     are capped, the text ends with one newline, CRLF files stay CRLF
//   - lines inside multi-line flow collections ({ ... }, [ ... ]) and comments' text are kept
// Indentation is only ever relative, so a file indented with 2, 3 or 4 spaces (or tabs) comes
// out indented with indent_step.
#include "yaml_tidy.h"
#include <cstring>
#include <vector>

namespace {

std::string rstrip(const std::string& s)
{
	size_t e = s.size();
	while (e > 0 && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
	return s.substr(0, e);
}

// leading-whitespace width with tabs expanded to tab_width stops
int indentWidth(const std::string& line, int tabWidth, size_t& firstNonWs)
{
	int w = 0;
	size_t i = 0;
	for (; i < line.size(); ++i) {
		if (line[i] == ' ') ++w;
		else if (line[i] == '\t') w += tabWidth - (w % tabWidth);
		else break;
	}
	firstNonWs = i;
	return w;
}

// the part of s before an unquoted # comment
std::string contentBeforeComment(const std::string& s)
{
	bool sq = false, dq = false;
	for (size_t i = 0; i < s.size(); ++i) {
		char c = s[i];
		if (sq) { if (c == '\'') { if (i + 1 < s.size() && s[i + 1] == '\'') { ++i; continue; } sq = false; } continue; }
		if (dq) { if (c == '\\') { ++i; continue; } if (c == '"') dq = false; continue; }
		if (c == '\'') { sq = true; continue; }
		if (c == '"') { dq = true; continue; }
		if (c == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) return rstrip(s.substr(0, i));
	}
	return rstrip(s);
}

int flowDelta(const std::string& s)
{
	std::string c = contentBeforeComment(s);
	bool sq = false, dq = false;
	int d = 0;
	for (size_t i = 0; i < c.size(); ++i) {
		char ch = c[i];
		if (sq) { if (ch == '\'') { if (i + 1 < c.size() && c[i + 1] == '\'') { ++i; continue; } sq = false; } continue; }
		if (dq) { if (ch == '\\') { ++i; continue; } if (ch == '"') dq = false; continue; }
		if (ch == '\'') { sq = true; continue; }
		if (ch == '"') { dq = true; continue; }
		if (ch == '{' || ch == '[') ++d;
		else if (ch == '}' || ch == ']') --d;
	}
	return d;
}

// a block scalar header token (|, >, |-, >+, |2, ...) at the end of content; hasDigit if it
// has an explicit indentation indicator
bool blockScalarHeader(const std::string& content, bool& valueOnly, bool& hasDigit)
{
	if (content.empty()) return false;
	size_t ws = content.find_last_of(" \t");
	std::string tok = ws == std::string::npos ? content : content.substr(ws + 1);
	std::string before = ws == std::string::npos ? "" : rstrip(content.substr(0, ws));
	if (tok.empty() || (tok[0] != '|' && tok[0] != '>')) return false;
	hasDigit = false;
	for (size_t i = 1; i < tok.size(); ++i) {
		if (tok[i] >= '1' && tok[i] <= '9') hasDigit = true;
		else if (tok[i] != '+' && tok[i] != '-') return false;
	}
	valueOnly = before.empty();
	if (valueOnly) return true;   // the whole (dash-stripped) content is the header, e.g. "- |"
	if (before.back() == ':') return true;
	// "key: !tag |" / "key: &anchor |"
	size_t ws2 = before.find_last_of(" \t");
	std::string prev = ws2 == std::string::npos ? before : before.substr(ws2 + 1);
	return (prev[0] == '!' || prev[0] == '&') && ws2 != std::string::npos && rstrip(before.substr(0, ws2)).back() == ':';
}

// position of the ":" that ends a mapping key in content (outside quotes), or npos
size_t keyColon(const std::string& c)
{
	bool sq = false, dq = false;
	for (size_t i = 0; i < c.size(); ++i) {
		char ch = c[i];
		if (sq) { if (ch == '\'') { if (i + 1 < c.size() && c[i + 1] == '\'') { ++i; continue; } sq = false; } continue; }
		if (dq) { if (ch == '\\') { ++i; continue; } if (ch == '"') dq = false; continue; }
		if (i == 0 && ch == '\'') { sq = true; continue; }
		if (i == 0 && ch == '"') { dq = true; continue; }
		if (i == 0 && (ch == '[' || ch == '{')) return std::string::npos;
		if (ch == ':' && (i + 1 == c.size() || c[i + 1] == ' ' || c[i + 1] == '\t')) return i;
	}
	return std::string::npos;
}

bool isDocMarker(const std::string& rest)
{
	if (rest.rfind("...", 0) == 0) return true;
	return rest.rfind("---", 0) == 0 && (rest.size() == 3 || rest[3] == ' ' || rest[3] == '\t');
}

struct Level { int src, dst; bool seq; };   // seq: a line that starts with "- "

}  // namespace

std::string yaml_tidy(const std::string& src, const TidyOptions& opt)
{
	if (src.empty()) return src;
	const bool crlf = src.find("\r\n") != std::string::npos;
	const int step = opt.indent_step < 1 ? 2 : opt.indent_step;
	const int tabW = opt.tab_width < 1 ? 2 : opt.tab_width;

	std::vector<std::string> lines;
	{
		std::string cur;
		for (char c : src) {
			if (c == '\n') { lines.push_back(cur); cur.clear(); }
			else if (c != '\r') cur += c;
		}
		lines.push_back(cur);
	}

	std::vector<std::string> out;
	std::vector<Level> stack;
	int pendingBlanks = 0;
	int flowDepth = 0;
	// block scalar state
	bool inBlock = false, blockVerbatim = false;
	int blockParentSrc = 0, blockBodySrc = -1, blockBodyDst = 0;
	// multi-line plain scalars: 1 = after "key:" (a scalar may follow), 2 = after "key: text"
	int plainKind = 0, plainParentSrc = 0, plainBodyDst = 0;
	// comment lines wait for the next content line and take its indentation
	std::vector<std::pair<size_t, int>> pendingComments;   // (index in out, fallback indentation)
	auto placeComments = [&](int dst) {
		for (auto& pc : pendingComments) out[pc.first] = std::string((size_t)(dst < 0 ? pc.second : dst), ' ') + out[pc.first];
		pendingComments.clear();
	};

	auto flushBlanks = [&]() {
		if (out.empty()) { pendingBlanks = 0; return; }   // no leading blank lines
		for (int i = 0; i < pendingBlanks && i < opt.max_blank; ++i) out.push_back("");
		pendingBlanks = 0;
	};
	// indentation for a line at source column s; pops (or, for comments, only peeks).
	// Sequences are always indented under their key (yamllint's default indent-sequences),
	// also when the source has "key:" and "- item" in the same column.
	auto place = [&](int s, bool isSeq, bool commit) -> int {
		size_t n = stack.size();
		while (n > 0 && stack[n - 1].src > s) --n;
		if (!isSeq)   // a key after a flush-left sequence belongs with the key above that sequence
			while (n > 1 && stack[n - 1].src == s && stack[n - 1].seq && stack[n - 2].src == s) --n;
		int dst;
		if (n > 0 && stack[n - 1].src == s && (stack[n - 1].seq == isSeq)) { dst = stack[n - 1].dst; if (commit) n--; }
		else dst = n == 0 ? 0 : stack[n - 1].dst + step;
		if (commit) stack.resize(n);
		return dst;
	};

	for (const std::string& raw : lines) {
		const bool blank = raw.find_first_not_of(" \t") == std::string::npos;

		if (inBlock) {
			if (blank) {
				// spaces beyond the body's indentation are part of the string
				size_t f2 = 0;
				int w2 = indentWidth(raw, tabW, f2);
				if (blockVerbatim) out.push_back(raw);
				else out.push_back(blockBodySrc >= 0 && w2 > blockBodySrc ? std::string((size_t)(blockBodyDst + w2 - blockBodySrc), ' ') : "");
				continue;
			}
			size_t fnw = 0;
			int w = indentWidth(raw, tabW, fnw);
			if (w > blockParentSrc) {
				if (blockVerbatim) { out.push_back(raw); continue; }
				if (blockBodySrc < 0) blockBodySrc = w;
				size_t spaces = raw.find_first_not_of(' ');
				if (spaces != std::string::npos && (int)spaces >= blockBodySrc) {
					// indented with spaces: anything after the indentation (tabs too) is content
					out.push_back(std::string((size_t)blockBodyDst, ' ') + raw.substr((size_t)blockBodySrc));
					continue;
				}
				int rel = w > blockBodySrc ? w - blockBodySrc : 0;   // tab-indented (not valid YAML): expand
				out.push_back(std::string((size_t)(blockBodyDst + rel), ' ') + raw.substr(fnw));
				continue;
			}
			inBlock = false;   // dedent: the block scalar ended
		}

		if (blank) { ++pendingBlanks; continue; }

		size_t fnw = 0;
		int s = indentWidth(raw, tabW, fnw);
		std::string rest = rstrip(raw.substr(fnw));
		flushBlanks();

		if (flowDepth > 0) {   // inside a multi-line { } or [ ]: keep the line
			out.push_back(opt.strip_trailing_ws ? rstrip(raw) : raw);
			flowDepth += flowDelta(rest);
			if (flowDepth < 0) flowDepth = 0;
			continue;
		}
		if (isDocMarker(rest)) {
			placeComments(0);
			out.push_back(rest);
			stack.clear();
			plainKind = 0;
			continue;
		}
		if (rest[0] == '#') {
			pendingComments.push_back({ out.size(), place(s, false, false) });
			out.push_back(rest);
			continue;
		}

		// a continuation line of a multi-line plain scalar: moves with its key like a block body
		if (plainKind && s > plainParentSrc) {
			bool startsNode = keyColon(contentBeforeComment(rest)) != std::string::npos || strchr("-[{&*!|>'\"?%@`", rest[0]);
			if (plainKind == 2 || !startsNode) {
				placeComments(plainBodyDst);
				inBlock = true;
				blockVerbatim = false;
				blockParentSrc = plainParentSrc;
				blockBodySrc = s;
				blockBodyDst = plainBodyDst;
				out.push_back(std::string((size_t)plainBodyDst, ' ') + rest);
				continue;
			}
		}
		plainKind = 0;

		bool isSeq = rest[0] == '-' && (rest.size() == 1 || rest[1] == ' ' || rest[1] == '\t');
		int dst = place(s, isSeq, true);
		stack.push_back({ s, dst, isSeq });
		placeComments(dst);
		std::string prefix(dst, ' ');
		// sequence dashes: "- ", "- - " ...; each opens a level at the content's column
		int curSrc = s, curDst = dst;
		while (!rest.empty() && rest[0] == '-' && (rest.size() == 1 || rest[1] == ' ' || rest[1] == '\t')) {
			size_t k = 1;
			int col = curSrc + 1;
			while (k < rest.size() && (rest[k] == ' ' || rest[k] == '\t')) { col += rest[k] == '\t' ? tabW - (col % tabW) : 1; ++k; }
			if (k >= rest.size()) { prefix += "-"; rest.clear(); break; }   // a lone "-": the value is on the next lines
			prefix += "- ";
			rest = rest.substr(k);
			curSrc = col;
			curDst += 2;
			bool contentIsSeq = rest[0] == '-' && (rest.size() == 1 || rest[1] == ' ' || rest[1] == '\t');   // "- - x"
			stack.push_back({ curSrc, curDst, contentIsSeq });
		}
		out.push_back(prefix + rest);

		std::string content = contentBeforeComment(rest);
		bool valueOnly = false, hasDigit = false;
		if (blockScalarHeader(content, valueOnly, hasDigit)) {
			inBlock = true;
			blockVerbatim = hasDigit;   // an explicit indentation indicator fixes the body's columns
			blockBodySrc = -1;
			if (valueOnly && stack.size() >= 2) {
				// "- |": the body belongs to the sequence entry
				blockParentSrc = stack[stack.size() - 2].src;
				blockBodyDst = stack.back().dst;
			}
			else {
				blockParentSrc = stack.back().src;
				blockBodyDst = stack.back().dst + step;
			}
		}
		else {
			flowDepth += flowDelta(rest);
			if (flowDepth < 0) flowDepth = 0;
			// can more-indented lines continue this line's value as a plain scalar?
			if (flowDepth == 0 && !content.empty()) {
				size_t colon = keyColon(content);
				std::string value = colon == std::string::npos ? content : content.substr(colon + 1);
				size_t v0 = value.find_first_not_of(" \t");
				value = v0 == std::string::npos ? "" : value.substr(v0);
				if (value.empty()) plainKind = colon == std::string::npos ? 0 : 1;   // "key:" - maybe a scalar below
				else plainKind = strchr("'\"[{&*!|>", value[0]) ? 0 : 2;          // "key: text" / "- text"
				plainParentSrc = stack.back().src;
				plainBodyDst = stack.back().dst + step;
			}
		}
	}

	placeComments(-1);
	while (!out.empty() && out.back().empty()) out.pop_back();
	std::string result;
	for (size_t i = 0; i < out.size(); ++i) {
		result += out[i];
		if (i + 1 < out.size()) result += '\n';
	}
	if (opt.final_newline && !result.empty()) result += '\n';
	if (crlf) {
		std::string tmp;
		tmp.reserve(result.size() + result.size() / 20);
		for (char c : result) { if (c == '\n') tmp += '\r'; tmp += c; }
		result.swap(tmp);
	}
	return result;
}
