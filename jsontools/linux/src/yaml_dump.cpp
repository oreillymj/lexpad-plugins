// JsonTools for Notepad++ for Linux: JSON to YAML (see yaml_dump.h).
#include "yaml_dump.h"
#include <glib.h>
#include <cmath>
#include <cstring>

namespace jt {

namespace {

// plain scalars that a YAML 1.1 or 1.2 parser would read as something other than a string
bool looksLikeOtherType(const std::string& s)
{
	static const GRegex* re = nullptr;
	if (!re) {
		const char* pat =
			"^(?:"
			"~|null|Null|NULL"
			"|y|Y|yes|Yes|YES|n|N|no|No|NO|true|True|TRUE|false|False|FALSE|on|On|ON|off|Off|OFF"
			"|[-+]?(?:0|[1-9][0-9_]*)"                                   // decimal ints
			"|[-+]?0[0-7_]+|0o[0-7]+"                                    // octal (1.1 and 1.2)
			"|[-+]?0x[0-9a-fA-F_]+|[-+]?0b[01_]+"                        // hex, binary
			"|[-+]?(?:[0-9][0-9_]*)?\\.[0-9_]*(?:[eE][-+]?[0-9]+)?"      // floats
			"|[-+]?[0-9][0-9_]*(?:\\.[0-9_]*)?[eE][-+]?[0-9]+"
			"|[-+]?[0-9][0-9_]*(?::[0-5]?[0-9])+(?:\\.[0-9_]*)?"         // sexagesimal (1.1)
			"|[-+]?\\.(?:inf|Inf|INF)|\\.(?:nan|NaN|NAN)"
			"|[0-9]{4}-[0-9]{1,2}-[0-9]{1,2}(?:[Tt ].*)?"                // timestamps
			"|<<|="                                                      // merge key, value key
			")$";
		re = g_regex_new(pat, (GRegexCompileFlags)0, (GRegexMatchFlags)0, nullptr);
	}
	return g_regex_match(re, s.c_str(), (GRegexMatchFlags)0, nullptr);
}

bool hasControlChars(const std::string& s, bool allowNewlineTab)
{
	for (unsigned char c : s) {
		if (c == '\n' || c == '\t') { if (!allowNewlineTab) return true; continue; }
		if (c < 0x20 || c == 0x7f) return true;
	}
	// non-printable Unicode (e.g. U+0085, U+2028, U+FEFF) must be escaped too
	for (const char* p = s.c_str(); *p; p = g_utf8_next_char(p)) {
		gunichar u = g_utf8_get_char(p);
		if (u == 0x85 || u == 0x2028 || u == 0x2029 || u == 0xFEFF || (u >= 0x80 && u < 0xA0)) return true;
	}
	return false;
}

bool canBePlain(const std::string& s)
{
	if (s.empty()) return false;
	if (looksLikeOtherType(s)) return false;
	if (hasControlChars(s, false)) return false;
	unsigned char c0 = (unsigned char)s[0];
	if (strchr("-?:,[]{}#&*!|>'\"%@`", c0)) {
		// "-", "?" and ":" may start a plain scalar when followed by a non-space ("-foo", ":x")
		if (!((c0 == '-' || c0 == '?' || c0 == ':') && s.size() > 1 && s[1] != ' ')) return false;
		if (c0 == '-' && s.compare(0, 3, "---") == 0) return false;
	}
	if (s.front() == ' ' || s.back() == ' ' || s.back() == ':') return false;
	if (s.find(": ") != std::string::npos || s.find(" #") != std::string::npos) return false;
	if (s.find_first_of(",[]{}") != std::string::npos) return false;   // safe inside flow collections too
	if (s == "..." ) return false;
	return true;
}

std::string doubleQuoted(const std::string& s)
{
	std::string o = "\"";
	const char* end = s.c_str() + s.size();
	for (const char* p = s.c_str(); p < end; p = *p ? g_utf8_next_char(p) : p + 1) {   // strings may contain NUL
		gunichar u = *p ? g_utf8_get_char(p) : 0;
		switch (u) {
			case '"': o += "\\\""; continue;
			case '\\': o += "\\\\"; continue;
			case '\n': o += "\\n"; continue;
			case '\t': o += "\\t"; continue;
			case '\r': o += "\\r"; continue;
			case '\b': o += "\\b"; continue;
			case '\f': o += "\\f"; continue;
			case 0: o += "\\0"; continue;
			case 0x1b: o += "\\e"; continue;
			case 0x85: o += "\\N"; continue;
			case 0xA0: o += "\\_"; continue;
			case 0x2028: o += "\\L"; continue;
			case 0x2029: o += "\\P"; continue;
			default: break;
		}
		if (u < 0x20 || u == 0x7f || (u >= 0x80 && u < 0xA0) || u == 0xFEFF) {
			char buf[16];
			snprintf(buf, sizeof buf, u <= 0xFF ? "\\x%02X" : "\\u%04X", (unsigned)u);
			o += buf;
			continue;
		}
		o.append(p, (size_t)(g_utf8_next_char(p) - p));   // u != 0 here
	}
	return o + "\"";
}

std::string quoteString(const std::string& s)
{
	if (canBePlain(s)) return s;
	if (!hasControlChars(s, false)) {
		std::string o = "'";
		for (char c : s) { if (c == '\'') o += "''"; else o += c; }
		return o + "'";
	}
	return doubleQuoted(s);
}

// a multi-line string that can be written as a literal block scalar
bool useBlockScalar(const std::string& s)
{
	if (s.find('\n') == std::string::npos) return false;
	if (hasControlChars(s, true) || s.find('\r') != std::string::npos) return false;
	// trailing spaces on a line, or a first line starting with a space, need the quoted form
	if (!s.empty() && (s[0] == ' ' || s[0] == '\t')) return false;
	for (size_t i = 0; i + 1 < s.size(); ++i) if ((s[i] == ' ' || s[i] == '\t') && s[i + 1] == '\n') return false;
	return true;
}

std::string scalar(const JNode& v)
{
	switch (v.type) {
		case NUL: return "null";
		case BOOL: return v.b ? "true" : "false";
		case INT: return std::to_string(v.i);
		case FLOAT:
			if (std::isnan(v.d)) return ".nan";
			if (std::isinf(v.d)) return v.d > 0 ? ".inf" : "-.inf";
			{
				// YAML 1.1 needs a '.' in floats with exponents ("1E+20" would be a string)
				std::string d = doubleToString(v.d);
				size_t e = d.find_first_of("eE");
				if (e != std::string::npos && d.find('.') == std::string::npos) d.insert(e, ".0");
				return d;
			}
		case STR: return quoteString(v.s);
		default: return "null";
	}
}

struct Emitter {
	int indent;
	const std::string& eol;
	std::string out;

	std::string pad(int col) const { return std::string((size_t)col, ' '); }

	// a value after "key:" or "- " (the cursor is just past the ':' or the '-')
	void valueAfter(const JNode& v, int col, bool afterDash)
	{
		if (v.type == OBJ && v.obj.size()) {
			if (afterDash) { out += ' '; mapping(v, col, true); }
			else { out += eol; mapping(v, col, false); }
			return;
		}
		if (v.type == ARR && v.arr.size()) {
			if (afterDash) { out += ' '; sequence(v, col, true); }
			else { out += eol; sequence(v, col, false); }
			return;
		}
		if (v.type == OBJ) { out += " {}" + eol; return; }
		if (v.type == ARR) { out += " []" + eol; return; }
		if (v.type == STR && useBlockScalar(v.s)) {
			size_t trailing = 0;
			while (trailing < v.s.size() && v.s[v.s.size() - 1 - trailing] == '\n') ++trailing;
			out += trailing == 0 ? " |-" : trailing == 1 ? " |" : " |+";
			out += eol;
			std::string body = v.s.substr(0, v.s.size() - trailing);
			size_t p = 0;
			while (true) {
				size_t e = body.find('\n', p);
				std::string line = body.substr(p, e == std::string::npos ? std::string::npos : e - p);
				if (!line.empty()) out += pad(col) + line;
				out += eol;
				if (e == std::string::npos) break;
				p = e + 1;
			}
			for (size_t k = 1; k < trailing; ++k) out += eol;
			return;
		}
		out += ' ' + scalar(v) + eol;
	}

	// firstInline: the first line continues the current line ("- key: value")
	void mapping(const JNode& o, int col, bool firstInline)
	{
		bool first = true;
		for (auto& kv : o.obj.items) {
			if (!(first && firstInline)) out += pad(col);
			first = false;
			out += quoteString(kv.first) + ":";
			valueAfter(*kv.second, col + indent, false);
		}
	}

	void sequence(const JNode& a, int col, bool firstInline)
	{
		bool first = true;
		for (auto& v : a.arr) {
			if (!(first && firstInline)) out += pad(col);
			first = false;
			out += "-";
			valueAfter(*v, col + 2, true);
		}
	}
};

}  // namespace

std::string dumpYaml(const JNode& json, int indent, const std::string& eol)
{
	Emitter e{ indent < 1 ? 2 : indent, eol, "" };
	if (json.type == OBJ && json.obj.size()) e.mapping(json, 0, false);
	else if (json.type == ARR && json.arr.size()) e.sequence(json, 0, false);
	else if (json.type == OBJ) e.out = "{}" + eol;
	else if (json.type == ARR) e.out = "[]" + eol;
	else if (json.type == STR && useBlockScalar(json.s)) { e.out = "---"; e.valueAfter(json, indent, false); }
	else e.out = scalar(json) + eol;
	return e.out;
}

}  // namespace jt
