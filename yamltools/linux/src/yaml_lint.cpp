// YAML Tools for Notepad++ for Linux: yamllint's default rules (see yaml_lint.h).
// The rules follow yamllint's own implementations (token-based rules use libyaml's tokens, as
// yamllint uses PyYAML's), with the same messages and positions.
#include "yaml_lint.h"
#include <yaml.h>
#include <glib.h>
#include <algorithm>
#include <cstring>
#include <map>
#include <set>

namespace yt {

namespace {

struct Tok {
	yaml_token_type_t type;
	int sline, scol, eline, ecol;   // 0-based, columns in characters
	size_t spos, epos;              // byte offsets
	bool plain = false;
	std::string value;              // scalar value, anchor/alias name
};

std::vector<Tok> scanTokens(const std::string& text, const LineIndex& li)
{
	std::vector<Tok> toks;
	yaml_parser_t p;
	yaml_parser_initialize(&p);
	yaml_parser_set_input_string(&p, reinterpret_cast<const unsigned char*>(text.data()), text.size());
	while (true) {
		yaml_token_t t;
		if (!yaml_parser_scan(&p, &t)) break;   // a syntax error: lint what came before it
		Tok k;
		k.type = t.type;
		k.sline = (int)t.start_mark.line;
		k.scol = (int)t.start_mark.column;
		k.eline = (int)t.end_mark.line;
		k.ecol = (int)t.end_mark.column;
		k.spos = li.offset(k.sline, k.scol);
		k.epos = li.offset(k.eline, k.ecol);
		if (t.type == YAML_SCALAR_TOKEN) {
			k.plain = t.data.scalar.style == YAML_PLAIN_SCALAR_STYLE;
			k.value.assign(reinterpret_cast<const char*>(t.data.scalar.value), t.data.scalar.length);
		}
		else if (t.type == YAML_ANCHOR_TOKEN) k.value = reinterpret_cast<const char*>(t.data.anchor.value);
		else if (t.type == YAML_ALIAS_TOKEN) k.value = reinterpret_cast<const char*>(t.data.alias.value);
		bool end = t.type == YAML_STREAM_END_TOKEN;
		yaml_token_delete(&t);
		toks.push_back(k);
		if (end) break;
	}
	yaml_parser_delete(&p);
	return toks;
}

struct Line {
	int no;            // 1-based
	size_t start, end; // bytes; end excludes "\n" and a "\r" before it
};

std::vector<Line> splitLines(const std::string& b)
{
	std::vector<Line> lines;
	size_t prev = 0;
	int no = 1;
	while (true) {
		size_t cur = b.find('\n', prev);
		if (cur == std::string::npos) break;
		size_t end = cur > prev && b[cur - 1] == '\r' ? cur - 1 : cur;
		lines.push_back({ no++, prev, end });
		prev = cur + 1;
	}
	if (prev < b.size()) lines.push_back({ no, prev, b.size() });
	return lines;
}

long chars(const std::string& s, size_t a, size_t b) { return b > a ? g_utf8_strlen(s.c_str() + a, (gssize)(b - a)) : 0; }

struct Linter {
	const std::string& text;
	const LintConfig& cfg;
	const YamlStream& stream;
	LineIndex li;
	std::vector<Problem> out;

	Linter(const std::string& t, const LintConfig& c, const YamlStream& s) : text(t), cfg(c), stream(s), li(t) {}

	void add(int line, int col, const char* level, const char* rule, const std::string& msg)
	{
		Problem p;
		p.line = line;
		p.col = std::max(1, col);
		p.level = level;
		p.rule = rule;
		p.message = msg;
		p.pos = li.offset(line - 1, p.col - 1);
		out.push_back(p);
	}

	// ---------------------------------------------------------------- line rules
	void lineRules()
	{
		std::vector<Line> lines = splitLines(text);
		for (const Line& l : lines) {
			long len = chars(text, l.start, l.end);
			if (cfg.newLinesUnix && l.start == 0 && text.size() > l.end && text[l.end] != '\n')
				add(1, (int)len + 1, "error", "new-lines", "wrong new line character: expected \\n");
			if (cfg.trailingSpaces && l.end > l.start) {
				size_t p = l.end;
				while (p > l.start && (text[p - 1] == ' ' || text[p - 1] == '\t')) --p;
				if (p != l.end) add(l.no, (int)chars(text, l.start, p) + 1, "error", "trailing-spaces", "trailing spaces");
			}
			if (cfg.lineLength && len > cfg.lineLengthMax) {
				bool allowed = false;
				size_t s = l.start;
				while (s < l.end && text[s] == ' ') ++s;
				if (s != l.end) {
					if (text[s] == '#') { while (s < l.end && text[s] == '#') ++s; ++s; }
					else if (text[s] == '-') s += 2;
					if (s >= l.end || text.substr(s, l.end - s).find(' ') == std::string::npos) allowed = true;
				}
				if (!allowed)
					add(l.no, cfg.lineLengthMax + 1, "error", "line-length",
						"line too long (" + std::to_string(len) + " > " + std::to_string(cfg.lineLengthMax) + " characters)");
			}
			if (cfg.newLineAtEndOfFile && l.end == text.size() && l.end > l.start)
				add(l.no, (int)len + 1, "error", "new-line-at-end-of-file", "no new line character at the end of file");
			if (cfg.emptyLines && l.start == l.end && l.end < text.size()) emptyLine(l);
		}
	}

	void emptyLine(const Line& l)
	{
		// only the last blank line of a run is reported
		if (text.compare(l.end, 2, "\n\n") == 0 || text.compare(l.end, 4, "\r\n\r\n") == 0) return;
		int blank = 0;
		size_t s = l.start;
		while (s >= 2 && text.compare(s - 2, 2, "\r\n") == 0) { ++blank; s -= 2; }
		while (s >= 1 && text[s - 1] == '\n') { ++blank; --s; }
		int max = cfg.emptyLinesMax;
		if (s == 0) { ++blank; max = 0; }   // start of the file (max-start 0)
		bool atEnd = (l.end == text.size() - 1 && text[l.end] == '\n') || (l.end == text.size() - 2 && text.compare(l.end, 2, "\r\n") == 0);
		if (atEnd) {
			if (l.end == 0) return;
			max = 0;   // max-end 0
		}
		if (blank > max) add(l.no, 1, "error", "empty-lines", "too many blank lines (" + std::to_string(blank) + " > " + std::to_string(max) + ")");
	}

	// ---------------------------------------------------------------- token rules
	static bool sameLineSpaces(const Tok& a, const Tok& b) { return a.eline == b.sline; }

	void spacesAfter(const Tok& t, const Tok* next, int min, int max, const char* rule, const char* minDesc, const char* maxDesc)
	{
		if (!next || t.eline != next->sline) return;
		int spaces = next->scol - t.ecol;
		if (max != -1 && spaces > max) add(t.sline + 1, next->scol, "error", rule, maxDesc);
		else if (min != -1 && spaces < min) add(t.sline + 1, next->scol + 1, "error", rule, minDesc);
	}

	void spacesBefore(const Tok& t, const Tok* prev, int min, int max, const char* rule, const char* minDesc, const char* maxDesc)
	{
		if (!prev || prev->eline != t.sline) return;
		if (prev->epos > 0 && text[prev->epos - 1] == '\n') return;
		int spaces = t.scol - prev->ecol;
		if (max != -1 && spaces > max) add(t.sline + 1, t.scol, "error", rule, maxDesc);
		else if (min != -1 && spaces < min) add(t.sline + 1, t.scol + 1, "error", rule, minDesc);
	}

	void tokenRules(const std::vector<Tok>& toks)
	{
		static const std::set<std::string> TRUTHY = { "YES", "Yes", "yes", "NO", "No", "no", "TRUE", "True", "true",
			"FALSE", "False", "false", "ON", "On", "on", "OFF", "Off", "off" };
		enum PT { MAP, SEQ };
		struct Parent { PT type; std::set<std::string> keys; };
		std::vector<Parent> parents;
		std::set<std::string> anchors;
		bool tagged = false;
		for (size_t i = 0; i < toks.size(); ++i) {
			const Tok& t = toks[i];
			const Tok* prev = i > 0 ? &toks[i - 1] : nullptr;
			const Tok* next = i + 1 < toks.size() ? &toks[i + 1] : nullptr;
			switch (t.type) {
				case YAML_VALUE_TOKEN:
					if (cfg.colons && !(prev && prev->type == YAML_ALIAS_TOKEN && t.spos - prev->epos == 1)) {
						spacesBefore(t, prev, -1, 0, "colons", "", "too many spaces before colon");
						spacesAfter(t, next, -1, 1, "colons", "", "too many spaces after colon");
					}
					break;
				case YAML_FLOW_ENTRY_TOKEN:
					if (cfg.commas) {
						if (prev && prev->eline < t.sline) add(t.sline + 1, std::max(1, t.scol), "error", "commas", "too many spaces before comma");
						else spacesBefore(t, prev, -1, 0, "commas", "", "too many spaces before comma");
						spacesAfter(t, next, 1, 1, "commas", "too few spaces after comma", "too many spaces after comma");
					}
					break;
				case YAML_BLOCK_ENTRY_TOKEN:
					if (cfg.hyphens) spacesAfter(t, next, -1, 1, "hyphens", "", "too many spaces after hyphen");
					break;
				case YAML_FLOW_MAPPING_START_TOKEN:
					if (cfg.braces) {
						if (next && next->type == YAML_FLOW_MAPPING_END_TOKEN)
							spacesAfter(t, next, 0, 0, "braces", "too few spaces inside empty braces", "too many spaces inside empty braces");
						else spacesAfter(t, next, 0, 0, "braces", "too few spaces inside braces", "too many spaces inside braces");
					}
					break;
				case YAML_FLOW_MAPPING_END_TOKEN:
					if (cfg.braces && !(prev && prev->type == YAML_FLOW_MAPPING_START_TOKEN))
						spacesBefore(t, prev, 0, 0, "braces", "too few spaces inside braces", "too many spaces inside braces");
					break;
				case YAML_FLOW_SEQUENCE_START_TOKEN:
					if (cfg.brackets) {
						if (next && next->type == YAML_FLOW_SEQUENCE_END_TOKEN)
							spacesAfter(t, next, 0, 0, "brackets", "too few spaces inside empty brackets", "too many spaces inside empty brackets");
						else spacesAfter(t, next, 0, 0, "brackets", "too few spaces inside brackets", "too many spaces inside brackets");
					}
					break;
				case YAML_FLOW_SEQUENCE_END_TOKEN:
					if (cfg.brackets && !(prev && prev->type == YAML_FLOW_SEQUENCE_START_TOKEN))
						spacesBefore(t, prev, 0, 0, "brackets", "too few spaces inside brackets", "too many spaces inside brackets");
					break;
				default: break;
			}
			// document-start
			if (cfg.documentStart && prev &&
			    (prev->type == YAML_STREAM_START_TOKEN || prev->type == YAML_DOCUMENT_END_TOKEN || prev->type == YAML_VERSION_DIRECTIVE_TOKEN || prev->type == YAML_TAG_DIRECTIVE_TOKEN) &&
			    !(t.type == YAML_DOCUMENT_START_TOKEN || t.type == YAML_VERSION_DIRECTIVE_TOKEN || t.type == YAML_TAG_DIRECTIVE_TOKEN || t.type == YAML_STREAM_END_TOKEN))
				add(t.sline + 1, 1, "warning", "document-start", "missing document start \"---\"");
			// anchors
			if (t.type == YAML_STREAM_START_TOKEN || t.type == YAML_DOCUMENT_START_TOKEN || t.type == YAML_DOCUMENT_END_TOKEN) anchors.clear();
			if (cfg.anchors && t.type == YAML_ANCHOR_TOKEN) {
				if (anchors.count(t.value)) add(t.sline + 1, t.scol + 1, "error", "anchors", "found duplicated anchor \"" + t.value + "\"");
				anchors.insert(t.value);
			}
			if (cfg.anchors && t.type == YAML_ALIAS_TOKEN && !anchors.count(t.value))
				add(t.sline + 1, t.scol + 1, "error", "anchors", "found undeclared alias \"" + t.value + "\"");
			// truthy
			if (t.type == YAML_TAG_TOKEN) tagged = true;
			else if (t.type == YAML_SCALAR_TOKEN) {
				if (cfg.truthy && !tagged && t.plain && prev &&
				    (prev->type == YAML_BLOCK_ENTRY_TOKEN || prev->type == YAML_FLOW_ENTRY_TOKEN || prev->type == YAML_FLOW_SEQUENCE_START_TOKEN ||
				     prev->type == YAML_VALUE_TOKEN || prev->type == YAML_KEY_TOKEN) &&
				    TRUTHY.count(t.value) && t.value != "true" && t.value != "false")
					add(t.sline + 1, t.scol + 1, "warning", "truthy", "truthy value should be one of [false, true]");
				tagged = false;
			}
			else if (t.type != YAML_ANCHOR_TOKEN) tagged = false;
			// key-duplicates
			switch (t.type) {
				case YAML_BLOCK_MAPPING_START_TOKEN: case YAML_FLOW_MAPPING_START_TOKEN: parents.push_back({ MAP, {} }); break;
				case YAML_BLOCK_SEQUENCE_START_TOKEN: case YAML_FLOW_SEQUENCE_START_TOKEN: parents.push_back({ SEQ, {} }); break;
				case YAML_BLOCK_END_TOKEN: case YAML_FLOW_MAPPING_END_TOKEN: case YAML_FLOW_SEQUENCE_END_TOKEN:
					if (!parents.empty()) parents.pop_back();
					break;
				case YAML_KEY_TOKEN:
					if (cfg.keyDuplicates && next && next->type == YAML_SCALAR_TOKEN && !parents.empty() && parents.back().type == MAP) {
						if (next->value != "<<" && !parents.back().keys.insert(next->value).second)
							add(next->sline + 1, next->scol + 1, "error", "key-duplicates", "duplication of key \"" + next->value + "\" in mapping");
					}
					break;
				default: break;
			}
		}
	}

	// ---------------------------------------------------------------- comments
	struct Comment { int line, col; size_t pos; const Tok* before; const Tok* after; bool inl; };

	std::vector<Comment> findComments(const std::vector<Tok>& toks)
	{
		std::vector<Comment> cs;
		for (size_t i = 0; i + 1 < toks.size(); ++i) {
			const Tok& a = toks[i];
			const Tok& b = toks[i + 1];
			size_t s = a.epos, e = b.spos;
			if (e <= s) continue;
			size_t p = s;
			while (p < e) {
				size_t nl = text.find('\n', p);
				size_t le = nl == std::string::npos || nl > e ? e : nl;
				size_t h = text.find('#', p);
				if (h != std::string::npos && h < le) {
					Comment c;
					c.pos = h;
					c.line = li.lineOf(h);
					c.col = li.colOf(h);
					c.before = &a;
					c.after = &b;
					c.inl = a.type != YAML_STREAM_START_TOKEN && c.line == a.eline + 1 && !(a.epos > 0 && text[a.epos - 1] == '\n');
					cs.push_back(c);
				}
				if (nl == std::string::npos || nl >= e) break;
				p = nl + 1;
			}
		}
		return cs;
	}

	int lineIndentOf(const Tok& t)
	{
		size_t s = li.lineStart(t.sline + 1), c = s;
		while (c < text.size() && text[c] == ' ') ++c;
		return (int)(c - s);
	}

	void commentRules(const std::vector<Tok>& toks)
	{
		std::vector<Comment> cs = findComments(toks);
		const Comment* before = nullptr;
		for (const Comment& c : cs) {
			if (cfg.comments) {
				if (c.inl && (long)c.pos - (long)c.before->epos < 2)
					add(c.line, c.col, "warning", "comments", "too few spaces before comment");
				size_t ts = c.pos + 1;
				while (ts < text.size() && text[ts] == '#') ++ts;
				if (ts < text.size()) {
					bool shebang = c.line == 1 && c.col == 1 && text[ts] == '!' && ts + 1 < text.size() && !g_ascii_isspace(text[ts + 1]);
					if (!shebang && text[ts] != ' ' && text[ts] != '\n' && text[ts] != '\r')
						add(c.line, c.col + (int)(ts - c.pos), "warning", "comments", "missing starting space in comment");
				}
			}
			// (yamllint only checks comments that are not on the line where the previous token ended,
			// which also leaves out a comment right after a block scalar)
			bool block = c.before->type == YAML_STREAM_START_TOKEN || c.before->eline + 1 != c.line;
			if (cfg.commentsIndentation && block) {
				int prevIndent = c.before->type == YAML_STREAM_START_TOKEN ? 0 : lineIndentOf(*c.before);
				int nextIndent = c.after->type == YAML_STREAM_END_TOKEN ? 0 : c.after->scol;
				if (prevIndent <= nextIndent) prevIndent = nextIndent;
				if (before && !before->inl && before->after == c.after) prevIndent = before->col - 1;
				if (c.col - 1 != prevIndent && c.col - 1 != nextIndent)
					add(c.line, c.col, "warning", "comments-indentation", "comment not indented like content");
			}
			before = &c;
		}
	}

	// ---------------------------------------------------------------- indentation
	// Every node that starts a line must be indented by `spaces` from its parent: the key of the
	// mapping value, or the dash of the sequence entry (with indent-sequences, a block sequence
	// that is a mapping value is indented under its key too). The step is the first one used.
	int spaces = 0;

	bool firstOnLine(size_t pos)
	{
		size_t s = li.lineStart(li.lineOf(pos));
		for (size_t p = s; p < pos; ++p) if (text[p] != ' ') return false;
		return true;
	}

	void checkIndent(size_t pos, int base)
	{
		if (!firstOnLine(pos)) return;
		int found = li.colOf(pos) - 1;
		if (base < 0) { if (found != 0) add(li.lineOf(pos), found + 1, "error", "indentation", "wrong indentation: expected 0 but found " + std::to_string(found)); return; }
		if (spaces == 0) {
			if (found > base) { spaces = found - base; return; }
			// the step isn't known yet
			add(li.lineOf(pos), found + 1, "error", "indentation", "wrong indentation: expected at least " + std::to_string(base + 1));
			return;
		}
		int expected = base + spaces;
		if (found != expected)
			add(li.lineOf(pos), found + 1, "error", "indentation", "wrong indentation: expected " + std::to_string(expected) + " but found " + std::to_string(found));
	}

	void indentationRule()
	{
		spaces = cfg.indentSpaces;
		yaml_parser_t p;
		yaml_parser_initialize(&p);
		yaml_parser_set_input_string(&p, reinterpret_cast<const unsigned char*>(text.data()), text.size());
		struct Frame {
			bool map; int col; bool flow; bool expectKey = true; int keyCol = 0; size_t keyPos = 0;
			// flow collections ([ ], { }) spanning lines: the line of the opening bracket and its
			// indentation, and the column every item that starts a line must have
			int openLine = 0, openLineIndent = 0, itemIndent = -1;
		};
		auto lineIndent = [&](size_t pos) {
			size_t s = li.lineStart(li.lineOf(pos)), c = s;
			while (c < text.size() && text[c] == ' ') ++c;
			return (int)(c - s);
		};
		auto wrong = [&](size_t pos, int expected, int found) {
			add(li.lineOf(pos), found + 1, "error", "indentation", "wrong indentation: expected " + std::to_string(expected) + " but found " + std::to_string(found));
		};
		std::vector<Frame> st;
		while (true) {
			yaml_event_t ev;
			if (!yaml_parser_parse(&p, &ev)) break;
			bool stop = ev.type == YAML_STREAM_END_EVENT;
			bool isNode = ev.type == YAML_SCALAR_EVENT || ev.type == YAML_ALIAS_EVENT || ev.type == YAML_SEQUENCE_START_EVENT || ev.type == YAML_MAPPING_START_EVENT;
			if (isNode) {
				size_t pos = li.offset((int)ev.start_mark.line, (int)ev.start_mark.column);
				bool flowNode = (ev.type == YAML_SEQUENCE_START_EVENT && ev.data.sequence_start.style == YAML_FLOW_SEQUENCE_STYLE) ||
				                (ev.type == YAML_MAPPING_START_EVENT && ev.data.mapping_start.style == YAML_FLOW_MAPPING_STYLE);
				bool scalarBlock = ev.type == YAML_SCALAR_EVENT && (ev.data.scalar.style == YAML_LITERAL_SCALAR_STYLE || ev.data.scalar.style == YAML_FOLDED_SCALAR_STYLE);
				if (st.empty()) checkIndent(pos, -1);
				else {
					Frame& f = st.back();
					if (!f.flow) {
						if (f.map) {
							if (f.expectKey) { f.keyCol = li.colOf(pos) - 1; f.keyPos = pos; }
							else if (!scalarBlock) {
								bool seq = ev.type == YAML_SEQUENCE_START_EVENT && !flowNode;
								if (!seq || cfg.indentSequences) checkIndent(pos, f.keyCol);
							}
							f.expectKey = !f.expectKey;
						}
						else if (!scalarBlock) checkIndent(pos, f.col);
					}
					else if (!f.map || f.expectKey) {
						// an item (or key) of a flow collection
						int found = li.colOf(pos) - 1;
						if (f.itemIndent < 0) {
							if (li.lineOf(pos) - 1 == f.openLine) f.itemIndent = found;   // [a, ...: items line up with the first
							else {
								checkIndent(pos, f.openLineIndent);
								f.itemIndent = spaces > 0 ? f.openLineIndent + spaces : found;
							}
						}
						else if (firstOnLine(pos) && found != f.itemIndent) wrong(pos, f.itemIndent, found);
						if (f.map) f.expectKey = false;
					}
					else f.expectKey = true;   // a flow mapping's value
				}
				if (ev.type == YAML_SEQUENCE_START_EVENT || ev.type == YAML_MAPPING_START_EVENT) {
					Frame f;
					f.map = ev.type == YAML_MAPPING_START_EVENT;
					f.col = li.colOf(pos) - 1;
					f.flow = flowNode || (!st.empty() && st.back().flow);
					f.openLine = li.lineOf(pos) - 1;
					f.openLineIndent = lineIndent(pos);
					st.push_back(f);
				}
			}
			else if (ev.type == YAML_SEQUENCE_END_EVENT || ev.type == YAML_MAPPING_END_EVENT) {
				if (!st.empty()) {
					Frame f = st.back();
					// a closing bracket on its own line lines up with the opening line
					size_t pos = li.offset((int)ev.start_mark.line, (int)ev.start_mark.column);
					if (f.flow && li.lineOf(pos) - 1 != f.openLine && pos < text.size() && (text[pos] == ']' || text[pos] == '}') && firstOnLine(pos)) {
						int found = li.colOf(pos) - 1;
						if (found != f.openLineIndent) wrong(pos, f.openLineIndent, found);
					}
					st.pop_back();
				}
			}
			else if (ev.type == YAML_DOCUMENT_START_EVENT) st.clear();
			yaml_event_delete(&ev);
			if (stop) break;
		}
		yaml_parser_delete(&p);
	}
};

}  // namespace

std::vector<Problem> lintYaml(const std::string& text, const LintConfig& cfg, const YamlStream& stream)
{
	Linter L(text, cfg, stream);
	std::vector<Tok> toks = scanTokens(text, L.li);
	L.lineRules();
	L.tokenRules(toks);
	L.commentRules(toks);
	if (cfg.indentation) L.indentationRule();
	if (stream.syntaxError) L.out.push_back(stream.error);
	// document numbers, and the order yamllint prints them in
	std::vector<std::pair<size_t, int>> docStarts;
	for (auto& d : stream.docs) docStarts.push_back({ d.startPos, d.index });
	for (auto& p : L.out) {
		p.doc = 1;
		for (auto& ds : docStarts) if (ds.first <= p.pos) p.doc = ds.second;
	}
	std::stable_sort(L.out.begin(), L.out.end(), [](const Problem& a, const Problem& b) {
		return a.line != b.line ? a.line < b.line : a.col < b.col;
	});
	return L.out;
}

}  // namespace yt
