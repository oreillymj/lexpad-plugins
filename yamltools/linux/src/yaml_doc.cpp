// YAML Tools for Notepad++ for Linux: YAML loading (see yaml_doc.h).
#include "yaml_doc.h"
#include <yaml.h>
#include <glib.h>
#include <cmath>
#include <cstring>

namespace yt {

using namespace jt;

// ---------------------------------------------------------------- LineIndex
LineIndex::LineIndex(const std::string& text) : text_(text)
{
	starts_.push_back(0);
	for (size_t i = 0; i < text.size(); ++i)
		if (text[i] == '\n') starts_.push_back(i + 1);
}

size_t LineIndex::offset(int line0, int col0) const
{
	if (line0 < 0) return 0;
	if ((size_t)line0 >= starts_.size()) return text_.size();
	size_t p = starts_[(size_t)line0];
	for (int c = 0; c < col0 && p < text_.size() && text_[p] != '\n'; ++c) {
		unsigned char ch = (unsigned char)text_[p];
		p += ch < 0x80 ? 1 : ch < 0xE0 ? 2 : ch < 0xF0 ? 3 : 4;
	}
	return std::min(p, text_.size());
}

int LineIndex::lineOf(size_t pos) const
{
	size_t lo = 0, hi = starts_.size();
	while (hi - lo > 1) {
		size_t mid = (lo + hi) / 2;
		if (starts_[mid] <= pos) lo = mid; else hi = mid;
	}
	return (int)lo + 1;
}

int LineIndex::colOf(size_t pos) const
{
	size_t s = starts_[(size_t)lineOf(pos) - 1];
	int c = 1;
	for (size_t p = s; p < pos && p < text_.size(); ++c) {
		unsigned char ch = (unsigned char)text_[p];
		p += ch < 0x80 ? 1 : ch < 0xE0 ? 2 : ch < 0xF0 ? 3 : 4;
	}
	return c;
}

size_t LineIndex::lineStart(int line1) const
{
	if (line1 < 1) return 0;
	if ((size_t)line1 > starts_.size()) return text_.size();
	return starts_[(size_t)line1 - 1];
}

namespace {

// ---------------------------------------------------------------- scalar resolution
bool fullMatch(const char* pattern, const std::string& s)
{
	return g_regex_match_simple(pattern, s.c_str(), (GRegexCompileFlags)0, (GRegexMatchFlags)0);
}

JP resolvePlain(const std::string& v)
{
	if (v.empty() || v == "~" || v == "null" || v == "Null" || v == "NULL") return mkNull();
	if (fullMatch("^(y|Y|yes|Yes|YES|true|True|TRUE|on|On|ON)$", v)) return mkBool(true);
	if (fullMatch("^(n|N|no|No|NO|false|False|FALSE|off|Off|OFF)$", v)) return mkBool(false);
	std::string d;
	for (char c : v) if (c != '_') d += c;
	if (fullMatch("^[-+]?(0|[1-9][0-9_]*)$", v)) {
		errno = 0;
		long long x = strtoll(d.c_str(), nullptr, 10);
		if (errno != ERANGE) return mkInt(x);
		return mkFloat(g_ascii_strtod(d.c_str(), nullptr));
	}
	if (fullMatch("^[-+]?0x[0-9a-fA-F_]+$", v) || fullMatch("^[-+]?0o?[0-7_]+$", v) || fullMatch("^[-+]?0b[01_]+$", v)) {
		bool neg = d[0] == '-';
		std::string body = (d[0] == '-' || d[0] == '+') ? d.substr(1) : d;
		int base = body[1] == 'x' ? 16 : body[1] == 'b' ? 2 : 8;
		std::string digits = base == 8 ? (body[1] == 'o' ? body.substr(2) : body.substr(1)) : body.substr(2);
		long long x = (long long)strtoull(digits.c_str(), nullptr, base);
		return mkInt(neg ? -x : x);
	}
	if (fullMatch("^[-+]?([0-9][0-9_]*)?\\.[0-9_]*([eE][-+]?[0-9]+)?$", v) && fullMatch(".*[0-9].*", v))
		return mkFloat(g_ascii_strtod(d.c_str(), nullptr));
	if (fullMatch("^[-+]?[0-9][0-9_]*[eE][-+]?[0-9]+$", v)) return mkFloat(g_ascii_strtod(d.c_str(), nullptr));
	if (fullMatch("^[-+]?\\.(inf|Inf|INF)$", v)) return mkFloat(v[0] == '-' ? -INFINITY : INFINITY);
	if (fullMatch("^\\.(nan|NaN|NAN)$", v)) return mkFloat(NAN);
	return mkStr(v);
}

JP resolveScalar(const std::string& v, yaml_scalar_style_t style, const char* tag)
{
	if (tag && strcmp(tag, "!") != 0) {
		std::string t = tag;
		if (t == "tag:yaml.org,2002:str") return mkStr(v);
		if (t == "tag:yaml.org,2002:null") return mkNull();
		if (t == "tag:yaml.org,2002:bool" || t == "tag:yaml.org,2002:int" || t == "tag:yaml.org,2002:float") {
			JP r = resolvePlain(v);
			return r;
		}
		return mkStr(v);   // a custom tag: keep the text
	}
	if (style != YAML_PLAIN_SCALAR_STYLE) return mkStr(v);
	return resolvePlain(v);
}

struct Frame {
	JP node;
	bool haveKey = false;
	std::string key;
	bool keyIsMerge = false;
	int keyLine = 0, keyCol = 0;
};

}  // namespace

YamlStream loadYaml(const std::string& text)
{
	YamlStream out;
	LineIndex li(text);
	yaml_parser_t parser;
	yaml_parser_initialize(&parser);
	yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char*>(text.data()), text.size());
	std::vector<Frame> stack;
	std::map<std::string, JP> anchors;
	YamlDocument* doc = nullptr;
	auto pos = [&](const yaml_mark_t& m) { return li.offset((int)m.line, (int)m.column); };
	auto add = [&](const JP& n, const yaml_event_t& ev) {
		if (stack.empty()) { if (doc) doc->root = n; return; }
		Frame& f = stack.back();
		if (f.node->type == ARR) { f.node->arr.push_back(n); return; }
		if (!f.haveKey) {
			f.haveKey = true;
			f.keyIsMerge = n->type == STR && n->s == "<<" && ev.type == YAML_SCALAR_EVENT && ev.data.scalar.style == YAML_PLAIN_SCALAR_STYLE;
			f.key = n->type == STR ? n->s : toString(*n);
			f.keyLine = (int)ev.start_mark.line + 1;
			f.keyCol = (int)ev.start_mark.column + 1;
			return;
		}
		f.haveKey = false;
		if (f.keyIsMerge && (n->type == OBJ || n->type == ARR)) {
			// merge keys: entries of the merged mapping(s) that the mapping doesn't have yet
			auto merge = [&](const JP& m) {
				if (m->type != OBJ) return;
				for (auto& kv : m->obj.items) if (!f.node->obj.has(kv.first)) f.node->obj.set(kv.first, kv.second);
			};
			if (n->type == OBJ) merge(n);
			else for (auto& m : n->arr) merge(m);
			return;
		}
		f.node->obj.set(f.key, n);
		if (doc) doc->keyLines[n.get()] = { f.keyLine, f.keyCol };
	};

	yaml_event_t ev;
	bool done = false;
	while (!done) {
		if (!yaml_parser_parse(&parser, &ev)) {
			out.syntaxError = true;
			Problem& p = out.error;
			const yaml_mark_t& m = parser.problem_mark;
			p.line = (int)m.line + 1;
			p.col = (int)m.column + 1;
			p.pos = pos(m);
			p.level = "error";
			p.rule = "syntax";
			std::string msg = parser.problem ? parser.problem : "invalid YAML";
			if (parser.context) msg += std::string(" ") + parser.context;
			p.message = "syntax error: " + msg;
			p.doc = doc ? doc->index : (int)out.docs.size() + 1;
			break;
		}
		switch (ev.type) {
			case YAML_STREAM_END_EVENT: done = true; break;
			case YAML_DOCUMENT_START_EVENT: {
				out.docs.emplace_back();
				doc = &out.docs.back();
				doc->index = (int)out.docs.size();
				doc->explicitStart = !ev.data.document_start.implicit;
				doc->startPos = pos(ev.start_mark);
				doc->startLine = (int)ev.start_mark.line + 1;
				doc->root = mkNull((int64_t)doc->startPos);
				anchors.clear();
				stack.clear();
				break;
			}
			case YAML_DOCUMENT_END_EVENT:
				if (doc) doc->endPos = pos(ev.end_mark);
				break;
			case YAML_ALIAS_EVENT: {
				std::string a = reinterpret_cast<const char*>(ev.data.alias.anchor);
				auto it = anchors.find(a);
				add(it == anchors.end() ? mkNull((int64_t)pos(ev.start_mark)) : it->second, ev);
				break;
			}
			case YAML_SCALAR_EVENT: {
				std::string v(reinterpret_cast<const char*>(ev.data.scalar.value), ev.data.scalar.length);
				JP n = resolveScalar(v, ev.data.scalar.style, reinterpret_cast<const char*>(ev.data.scalar.tag));
				n->position = (int64_t)pos(ev.start_mark);
				if (doc) {
					ScalarSpan sp;
					sp.start = (size_t)n->position;
					sp.end = pos(ev.end_mark);
					sp.style = (int)ev.data.scalar.style;
					sp.line = (int)ev.start_mark.line + 1;
					sp.col = (int)ev.start_mark.column + 1;
					doc->scalars[n.get()] = sp;
				}
				if (ev.data.scalar.anchor) anchors[reinterpret_cast<const char*>(ev.data.scalar.anchor)] = n;
				add(n, ev);
				break;
			}
			case YAML_SEQUENCE_START_EVENT:
			case YAML_MAPPING_START_EVENT: {
				bool isSeq = ev.type == YAML_SEQUENCE_START_EVENT;
				JP n = isSeq ? mkArr((int64_t)pos(ev.start_mark)) : mkObj((int64_t)pos(ev.start_mark));
				const yaml_char_t* anchor = isSeq ? ev.data.sequence_start.anchor : ev.data.mapping_start.anchor;
				if (anchor) anchors[reinterpret_cast<const char*>(anchor)] = n;
				Frame f;
				f.node = n;
				stack.push_back(f);
				break;
			}
			case YAML_SEQUENCE_END_EVENT:
			case YAML_MAPPING_END_EVENT: {
				JP n = stack.back().node;
				stack.pop_back();
				// the key that introduced this collection was recorded at its start; add it now
				add(n, ev);
				break;
			}
			default: break;
		}
		yaml_event_delete(&ev);
	}
	if (out.syntaxError) yaml_event_delete(&ev);
	yaml_parser_delete(&parser);
	// a document that ended at the error has no end position yet
	for (auto& d : out.docs) if (d.endPos < d.startPos) d.endPos = text.size();
	return out;
}

}  // namespace yt
