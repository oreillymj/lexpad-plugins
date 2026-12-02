// JsonTools for Notepad++ for Linux: lenient JSON parser (see json_parser.h).
// A port of JsonTools' JsonParser (Apache-2.0): the same error recovery (e.g. a ':' inside an
// array is taken as a missing ']'), lint messages, severities and partial results on fatal
// errors. It works on UTF-8 bytes, so positions are byte offsets (= Scintilla positions).
#include "json_parser.h"
#include <glib.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace jt {

const char* severityName(Severity s)
{
	switch (s) {
		case Severity::STRICT: return "STRICT";
		case Severity::OK: return "OK";
		case Severity::NAN_INF: return "NAN_INF";
		case Severity::JSONC: return "JSONC";
		case Severity::JSON5: return "JSON5";
		case Severity::BAD: return "BAD";
		default: return "FATAL";
	}
}

namespace {

const int MAX_RECURSION_DEPTH = 512;

// a key that may be unquoted (JSON5): ECMAScript identifier characters, or \uXXXX escapes
GRegex* unquotedKeyRegex()
{
	static GRegex* re = nullptr;
	if (!re) {
		const char* start = "(?:[_\\$\\p{Lu}\\p{Ll}\\p{Lt}\\p{Lm}\\p{Lo}\\p{Nl}]|\\\\u[\\da-f]{4})";
		std::string pat = std::string(start) + "(?:[\\p{Mn}\\p{Mc}\\p{Nd}\\p{Pc}\\x{200c}\\x{200d}]|" + start + ")*";
		re = g_regex_new(pat.c_str(), (GRegexCompileFlags)(G_REGEX_CASELESS | G_REGEX_ANCHORED), (GRegexMatchFlags)0, nullptr);
	}
	return re;
}

void appendCodePoint(std::string& out, gunichar u)
{
	char buf[8];
	out.append(buf, (size_t)g_unichar_to_utf8(u, buf));
}

struct Parser {
	const std::string& inp;
	const ParserOptions& o;
	ParseResult& r;
	size_t ii = 0;
	Severity state = Severity::STRICT;
	gunichar pendingHigh = 0;   // a \uD800-\uDBFF escape waiting for its low surrogate

	Parser(const std::string& text, const ParserOptions& opts, ParseResult& res) : inp(text), o(opts), r(res) {}

	size_t len() const { return inp.size(); }
	bool fatal() const { return state == Severity::FATAL; }

	// upstream's HandleError: raise the state; record lint above the logger level (at the
	// current position, with the character at `pos`); return whether the state is now FATAL
	bool err(Severity sev, const std::string& msg, size_t pos)
	{
		if (state < sev) state = sev;
		if (sev > o.loggerLevel) {
			Lint l;
			l.message = msg;
			l.pos = (int64_t)ii;
			l.severity = sev;
			l.curChar = pos < len() ? inp[pos] : 0;
			r.lint.push_back(l);
		}
		return fatal();
	}

	// a whitespace character that only JSON5 allows (U+00A0, U+2028, U+FEFF, ...); its UTF-8 length or 0
	size_t json5Whitespace(size_t at) const
	{
		unsigned char c = (unsigned char)inp[at];
		if (c < 0x80) return 0;
		gunichar u = g_utf8_get_char_validated(inp.c_str() + at, (gssize)(len() - at));
		if (u == (gunichar)-1 || u == (gunichar)-2) return 0;
		switch (u) {
			case 0x2028: case 0x2029: case 0xFEFF: case 0xA0: case 0x1680:
			case 0x2000: case 0x2001: case 0x2002: case 0x2003: case 0x2004: case 0x2005:
			case 0x2006: case 0x2007: case 0x2008: case 0x2009: case 0x200A:
			case 0x202F: case 0x205F: case 0x3000:
				return (size_t)(g_utf8_next_char(inp.c_str() + at) - (inp.c_str() + at));
			default: return 0;
		}
	}

	void consumeLine()
	{
		while (ii < len()) if (inp[ii++] == '\n') return;
	}

	// end of the content of a single-line comment ending at ii (before "\r\n" or "\n")
	size_t endOfPreviousLine(size_t start) const
	{
		size_t pos = ii >= len() ? len() - 1 : ii - 1;
		if (pos <= start) return start == len() - 1 ? len() : start;
		if (inp[pos] != '\n') return pos + 1;
		if (pos >= 1 && inp[pos - 1] == '\r') return pos - 1;
		return pos;
	}

	void addComment(size_t contentStart, size_t contentEnd, bool multiline, size_t startPos)
	{
		if (!o.rememberComments) return;
		if (contentEnd < contentStart) contentEnd = contentStart;
		r.comments.push_back({ inp.substr(contentStart, contentEnd - contentStart), multiline, (int64_t)startPos });
	}

	bool consumeInsignificantChars()
	{
		while (ii < len()) {
			char c = inp[ii];
			switch (c) {
				case ' ': case '\t': case '\r': case '\n': ii++; break;
				case '/': {
					size_t commentStart = ii, contentStart = ii + 2, contentEnd;
					bool multiline;
					ii++;
					if (ii == len()) { err(Severity::FATAL, "Expected JavaScript comment after '/'", len() - 1); return false; }
					err(Severity::JSONC, "JavaScript comments are not allowed in the original JSON specification", ii);
					c = inp[ii];
					if (c == '/') {
						multiline = false;
						consumeLine();
						contentEnd = endOfPreviousLine(contentStart);
					}
					else if (c == '*') {
						multiline = true;
						bool ended = false;
						while (ii < len() - 1) {
							c = inp[ii++];
							if (c == '*' && inp[ii] == '/') { ended = true; ii++; break; }
						}
						if (!ended) {
							err(Severity::BAD, "Unterminated multi-line comment", len() - 1);
							ii++;
							return false;
						}
						contentEnd = ii - 2;
					}
					else { err(Severity::FATAL, "Expected JavaScript comment after '/'", ii); return false; }
					addComment(contentStart, contentEnd, multiline, commentStart);
					break;
				}
				case '#': {
					size_t commentStart = ii, contentStart = ii + 1;
					err(Severity::BAD, "Python-style '#' comments are not allowed in any well-accepted JSON specification", ii);
					consumeLine();
					addComment(contentStart, endOfPreviousLine(contentStart), false, commentStart);
					break;
				}
				default: {
					size_t w = json5Whitespace(ii);
					if (!w) return true;
					err(Severity::JSON5, "Whitespace characters other than ' ', '\\t', '\\r', and '\\n' are only allowed in JSON5", ii);
					ii += w;
				}
			}
		}
		return true;
	}

	// reads `length` hex digits at ii; -1 (and a fatal error) if they aren't valid
	long parseHexChar(int length)
	{
		if (ii + (size_t)length >= len()) {
			err(Severity::FATAL, "Could not find valid hexadecimal of length " + std::to_string(length), ii);
			return -1;
		}
		std::string hex = inp.substr(ii, (size_t)length);
		ii += (size_t)length - 1;   // the caller moves past the last digit
		std::string t = hex;
		while (!t.empty() && g_ascii_isspace(t.back())) t.pop_back();   // .NET's HexNumber style allows surrounding spaces
		size_t b = 0;
		while (b < t.size() && g_ascii_isspace(t[b])) ++b;
		t = t.substr(b);
		bool ok = !t.empty();
		for (char h : t) if (!g_ascii_isxdigit(h)) ok = false;
		if (!ok) {
			err(Severity::FATAL, "Could not find valid hexadecimal of length " + std::to_string(length), ii);
			return -1;
		}
		return strtol(t.c_str(), nullptr, 16);
	}

	// upstream's HandleCharErrors: lint control characters; true if parsing must stop
	bool handleCharErrors(long c, size_t at)
	{
		if (c < 0x20) {
			if (c == '\n') return err(Severity::BAD, "String literal contains newline", at);
			if (c < 0) return true;
			return err(Severity::OK, "Control characters (ASCII code less than 0x20) are disallowed inside strings under the strict JSON specification", at);
		}
		return false;
	}

	// appends a UTF-16 code unit from a \u escape, pairing surrogates
	void appendUnit(std::string& sb, long unit)
	{
		if (unit >= 0xD800 && unit < 0xDC00) {
			if (pendingHigh) appendCodePoint(sb, 0xFFFD);
			pendingHigh = (gunichar)unit;
			return;
		}
		if (unit >= 0xDC00 && unit < 0xE000) {
			if (pendingHigh) { appendCodePoint(sb, 0x10000 + ((pendingHigh - 0xD800) << 10) + ((gunichar)unit - 0xDC00)); pendingHigh = 0; }
			else appendCodePoint(sb, 0xFFFD);
			return;
		}
		flushHigh(sb);
		appendCodePoint(sb, (gunichar)unit);
	}

	void flushHigh(std::string& sb)
	{
		if (pendingHigh) { appendCodePoint(sb, 0xFFFD); pendingHigh = 0; }
	}

	static bool escapeMap(char c, char& out)
	{
		switch (c) {
			case '\\': out = '\\'; return true;
			case 'n': out = '\n'; return true;
			case 'r': out = '\r'; return true;
			case 'b': out = '\b'; return true;
			case 't': out = '\t'; return true;
			case 'f': out = '\f'; return true;
			case '/': out = '/'; return true;
			case 'v': out = '\x0b'; return true;
			case '\'': out = '\''; return true;
			case '"': out = '"'; return true;
			default: return false;
		}
	}

	// the shared escape handling of strings and keys; false if parsing must stop
	bool handleEscape(std::string& sb, char quoteChar)
	{
		char next = inp[ii + 1], esc;
		if (next == quoteChar) { flushHigh(sb); sb += quoteChar; ii += 1; }
		else if (escapeMap(next, esc)) { flushHigh(sb); sb += esc; ii += 1; }
		else if (next == 'u') {
			ii += 2;
			long h = parseHexChar(4);
			if (handleCharErrors(h, ii)) return false;
			appendUnit(sb, h);
		}
		else if (next == '\n' || next == '\r') {
			err(Severity::JSON5, "Escaped newline characters are only allowed in JSON5", ii + 1);
			ii++;
			if (next == '\r' && ii < len() - 1 && inp[ii + 1] == '\n') ii++;
		}
		else if (next == 'x') {
			ii += 2;
			long h = parseHexChar(2);
			if (handleCharErrors(h, ii)) return false;
			err(Severity::JSON5, "\\x escapes are only allowed in JSON5", ii);
			flushHigh(sb);
			appendCodePoint(sb, (gunichar)h);
		}
		else err(Severity::JSON5, std::string("Escaped char '") + next + "' is only allowed in JSON5", ii + 1);
		return true;
	}

	JP parseString()
	{
		size_t start = ii;
		char quoteChar = inp[ii++];
		if (quoteChar == '\'') err(Severity::JSON5, "Singlequoted strings are only allowed in JSON5", ii);
		std::string sb;
		pendingHigh = 0;
		while (true) {
			if (ii >= len()) {
				err(Severity::BAD, "Unterminated string literal starting at position " + std::to_string(start), ii - 1);
				break;
			}
			char c = inp[ii];
			if (c == quoteChar) break;
			if (c == '\\') {
				if (ii >= len() - 2) {
					err(Severity::BAD, "Unterminated string literal starting at position " + std::to_string(start), len() - 1);
					ii++;
					continue;
				}
				if (!handleEscape(sb, quoteChar)) break;
			}
			else {
				if (handleCharErrors((unsigned char)c, ii)) break;
				flushHigh(sb);
				sb += c;
			}
			ii++;
		}
		flushHigh(sb);
		ii++;
		return mkStr(sb, (int64_t)start);
	}

	// false = no key (null in upstream)
	bool parseKey(std::string& key)
	{
		char quoteChar = inp[ii];
		if (quoteChar == '\'') err(Severity::JSON5, "Singlequoted strings are only allowed in JSON5", ii);
		if (quoteChar != '\'' && quoteChar != '"') return parseUnquotedKey(key);
		ii++;
		std::string sb;
		pendingHigh = 0;
		while (true) {
			if (ii >= len()) { err(Severity::FATAL, "Unterminated object key", ii - 1); return false; }
			char c = inp[ii];
			if (c == quoteChar) break;
			if (c == '\\') {
				if (ii >= len() - 2) { err(Severity::FATAL, "Unterminated object key", len() - 1); return false; }
				if (!handleEscape(sb, quoteChar)) break;
			}
			else if ((unsigned char)c < 0x20) {
				if (c == '\n') err(Severity::BAD, "Object key contains newline", ii);
				else err(Severity::OK, "Control characters (ASCII code less than 0x20) are disallowed inside strings under the strict JSON specification", ii);
				flushHigh(sb);
				sb += c;
			}
			else { flushHigh(sb); sb += c; }
			ii++;
		}
		flushHigh(sb);
		ii++;
		key = sb;
		return true;
	}

	bool parseUnquotedKey(std::string& key)
	{
		GMatchInfo* mi = nullptr;
		bool m = g_regex_match_full(unquotedKeyRegex(), inp.c_str(), (gssize)len(), (gint)ii, (GRegexMatchFlags)0, &mi, nullptr);
		gint ms = -1, me = -1;
		if (m) g_match_info_fetch_pos(mi, 0, &ms, &me);
		g_match_info_free(mi);
		if (!m || (size_t)ms != ii) {
			err(Severity::BAD, "No valid unquoted key beginning at " + std::to_string(ii), ii);
			return false;
		}
		err(Severity::JSON5, "Unquoted keys are only allowed in JSON5", ii);
		std::string result = inp.substr(ii, (size_t)(me - ms));
		ii = (size_t)me;
		// decode \uXXXX escapes
		std::string out;
		pendingHigh = 0;
		for (size_t k = 0; k < result.size();) {
			if (result[k] == '\\' && k + 5 < result.size() && result[k + 1] == 'u') {
				long h = strtol(result.substr(k + 2, 4).c_str(), nullptr, 16);
				if (handleCharErrors(h, ii)) return false;
				appendUnit(out, h);
				k += 6;
			}
			else { flushHigh(out); out += result[k++]; }
		}
		flushHigh(out);
		key = out;
		return true;
	}

	static bool validDouble(const std::string& s)
	{
		size_t k = 0;
		if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
		size_t digits = 0;
		while (k < s.size() && isdigit((unsigned char)s[k])) { ++k; ++digits; }
		if (k < s.size() && s[k] == '.') { ++k; while (k < s.size() && isdigit((unsigned char)s[k])) { ++k; ++digits; } }
		if (!digits) return false;
		if (k < s.size() && (s[k] == 'e' || s[k] == 'E')) {
			++k;
			if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
			size_t ed = 0;
			while (k < s.size() && isdigit((unsigned char)s[k])) { ++k; ++ed; }
			if (!ed) return false;
		}
		return k == s.size();
	}

	JP parseNumber()
	{
		int parsed = 1;
		size_t start = ii, startPos = ii;
		char c = inp[ii];
		bool negative = false;
		if (c < '0' || c > '9') {
			if (c == 'n') {
				if (ii + 4 <= len() && inp.compare(ii, 4, "null") == 0) { ii += 4; return mkNull((int64_t)startPos); }
				if (ii + 3 <= len() && inp.compare(ii, 3, "nan") == 0) {
					err(Severity::BAD, "nan is not a valid representation of Not a Number in JSON", ii);
					ii += 3;
					return mkFloat(NAN, (int64_t)startPos);
				}
				err(Severity::FATAL, "Expected literal starting with 'n' to be null or nan", ii + 1);
				return mkNull((int64_t)startPos);
			}
			if (c == '-' || c == '+') {
				if (c == '+') err(Severity::JSON5, "Leading + signs in numbers are only allowed in JSON5", ii);
				else negative = true;
				ii++;
				if (ii >= len()) {
					err(Severity::FATAL, std::string("'") + c + "' sign at end of document", len() - 1);
					return mkNull((int64_t)startPos);
				}
			}
			c = inp[ii];
			if (c == 'I') {
				if (ii + 8 <= len() && inp.compare(ii, 8, "Infinity") == 0) {
					err(Severity::NAN_INF, "Infinity is not allowed in the original JSON specification", ii);
					ii += 8;
					return mkFloat(negative ? -INFINITY : INFINITY, (int64_t)startPos);
				}
				err(Severity::FATAL, "Expected literal starting with 'I' to be Infinity", ii + 1);
				return mkNull((int64_t)startPos);
			}
			if (c == 'N') {
				if (ii + 3 <= len() && inp.compare(ii, 3, "NaN") == 0) {
					err(Severity::NAN_INF, "NaN is not allowed in the original JSON specification", ii);
					ii += 3;
					return mkFloat(NAN, (int64_t)startPos);
				}
				if (ii + 4 <= len() && inp.compare(ii, 4, "None") == 0) {
					ii += 4;
					err(Severity::BAD, "None is not allowed in any JSON specification", ii);
					return mkNull((int64_t)startPos);
				}
				err(Severity::FATAL, "Expected literal starting with 'N' to be NaN or None", ii + 1);
				return mkNull((int64_t)startPos);
			}
			if (c == 'i') {
				if (ii + 3 <= len() && inp.compare(ii, 3, "inf") == 0) {
					err(Severity::BAD, "inf is not the correct representation of Infinity in JSON", ii);
					ii += 3;
					return mkFloat(negative ? -INFINITY : INFINITY, (int64_t)startPos);
				}
				err(Severity::FATAL, "Expected literal starting with 'i' to be inf", ii);
				return mkNull((int64_t)startPos);
			}
		}
		if (c == '0' && ii < len() - 1) {
			char next = inp[ii + 1];
			if (next == 'x') {
				err(Severity::JSON5, "Hexadecimal numbers are only allowed in JSON5", ii);
				ii += 2;
				start = ii;
				while (ii < len() && g_ascii_isxdigit(inp[ii])) ii++;
				std::string hex = inp.substr(start, ii - start);
				size_t nz = hex.find_first_not_of('0');
				std::string sig = nz == std::string::npos ? "0" : hex.substr(nz);
				if (hex.empty() || sig.size() > 16) {
					err(Severity::FATAL, "Hex number too large for a 64-bit signed integer type", start);
					return mkNull((int64_t)startPos);
				}
				// like .NET's long.Parse(HexNumber): 16 digits are a two's complement bit pattern
				int64_t v = (int64_t)strtoull(sig.c_str(), nullptr, 16);
				return mkInt(negative ? -v : v, (int64_t)startPos);
			}
			else if (next >= '0' && next <= '9')
				err(Severity::BAD, "Numbers with an unnecessary leading 0 (like \"01\") are not allowed in any JSON specification", ii);
		}
		while (ii < len()) {
			c = inp[ii];
			if (c >= '0' && c <= '9') ii++;
			else if (c == '.') {
				if (parsed != 1) { err(Severity::FATAL, "Number with a decimal point in the wrong place", ii); break; }
				if (ii == start) err(Severity::JSON5, "Numbers with a leading decimal point are only allowed in JSON5", startPos);
				parsed = 3;
				ii++;
			}
			else if (c == 'e' || c == 'E') {
				if (parsed & 4) break;
				if (ii >= 1 && inp[ii - 1] == '.') err(Severity::JSON5, "Numbers with a trailing decimal point are only allowed in JSON5", startPos);
				parsed += 4;
				ii++;
				if (ii < len()) { c = inp[ii]; if (c == '+' || c == '-') ii++; }
				else {
					err(Severity::FATAL, "Scientific notation 'e' with no number following", len() - 1);
					return mkNull((int64_t)startPos);
				}
			}
			else if (c == '/' && ii < len() - 1) {
				char nc = inp[ii + 1];
				if (!((nc >= '0' && nc <= '9') || nc == '-' || nc == '.' || nc == '+')) break;
				err(Severity::BAD, "Fractions of the form 1/3 are not allowed in any JSON specification", startPos);
				double numer = g_ascii_strtod(inp.substr(start, ii - start).c_str(), nullptr);
				ii++;
				JP denom = parseNumber();
				if (fatal()) return mkFloat(numer, (int64_t)startPos);
				double d = denom->type == INT ? (double)denom->i : denom->type == FLOAT ? denom->d : 0;
				return mkFloat(numer / d, (int64_t)startPos);
			}
			else break;
		}
		std::string numstr = inp.substr(start, ii - start);
		auto quoted = [&]() { return strToString(numstr, true); };
		if (parsed == 1) {
			bool digitsOnly = !numstr.empty();
			size_t k = (numstr[0] == '+' || numstr[0] == '-') ? 1 : 0;
			if (k >= numstr.size()) digitsOnly = false;
			for (size_t q = k; q < numstr.size(); ++q) if (!isdigit((unsigned char)numstr[q])) digitsOnly = false;
			if (!digitsOnly) {
				err(Severity::BAD, "Number string " + quoted() + " had bad format", startPos);
				return mkFloat(NAN, (int64_t)startPos);
			}
			errno = 0;
			long long v = strtoll(numstr.c_str(), nullptr, 10);
			if (errno != ERANGE) return mkInt(v, (int64_t)startPos);
			// too big for a 64-bit integer: a double, with loss of precision
		}
		double num;
		if (!validDouble(numstr)) {
			err(Severity::BAD, "Number string " + quoted() + " had bad format", startPos);
			num = NAN;
		}
		else {
			errno = 0;
			num = g_ascii_strtod(numstr.c_str(), nullptr);
			if (errno == ERANGE && std::isinf(num)) {
				num = negative ? -INFINITY : INFINITY;
				err(Severity::BAD, "Number string " + quoted() + " is too large for a 64-bit floating point number", startPos);
			}
		}
		if (!numstr.empty() && numstr.back() == '.') err(Severity::JSON5, "Numbers with a trailing decimal point are only allowed in JSON5", startPos);
		return mkFloat(num, (int64_t)startPos);
	}

	JP parseArray(int depth)
	{
		JP arr = mkArr((int64_t)ii);
		bool seenComma = false;
		ii++;
		if (depth == MAX_RECURSION_DEPTH) {
			err(Severity::FATAL, "Maximum recursion depth (" + std::to_string(MAX_RECURSION_DEPTH) + ") reached", ii);
			return arr;
		}
		auto& children = arr->arr;
		while (ii < len()) {
			if (!consumeInsignificantChars()) return arr;
			if (ii >= len()) break;
			char c = inp[ii];
			if (c == ',') {
				if (seenComma) err(Severity::BAD, "Two consecutive commas after element " + std::to_string((long)children.size() - 1) + " of array", ii);
				seenComma = true;
				if (children.empty()) err(Severity::BAD, "Comma before first value in array", ii);
				ii++;
				continue;
			}
			if (c == ']') {
				if (seenComma) err(Severity::JSON5, "Comma after last element of array", ii);
				ii++;
				return arr;
			}
			if (c == '}') {
				err(Severity::BAD, "Expected ']' at the end of an array, but found '}'", ii);
				if (seenComma) err(Severity::JSON5, "Comma after last element of array", ii);
				ii++;
				return arr;
			}
			if (!children.empty() && !seenComma) err(Severity::BAD, "No comma between array members", ii);
			seenComma = false;
			size_t before = ii;
			JP v = parseSomething(depth);
			if (v->type == STR && ii < len() && inp[ii] == ':') {
				// probably a missing ']' of an array that's the value of an object key
				err(Severity::BAD, "':' (key-value separator) where ',' between array members expected. Maybe you forgot to close the array?", ii);
				ii = before;
				return arr;
			}
			children.push_back(v);
			if (fatal()) return arr;
		}
		ii++;
		err(Severity::BAD, "Unterminated array", len() - 1);
		return arr;
	}

	JP parseObject(int depth)
	{
		JP obj = mkObj((int64_t)ii);
		bool seenComma = false;
		ii++;
		if (depth == MAX_RECURSION_DEPTH) {
			err(Severity::FATAL, "Maximum recursion depth (" + std::to_string(MAX_RECURSION_DEPTH) + ") reached", ii);
			return obj;
		}
		auto& children = obj->obj;
		while (ii < len()) {
			if (!consumeInsignificantChars()) return obj;
			if (ii >= len()) break;
			char c = inp[ii];
			if (c == ',') {
				if (seenComma) err(Severity::BAD, "Two consecutive commas after key-value pair " + std::to_string((long)children.size() - 1) + " of object", ii);
				seenComma = true;
				if (children.size() == 0) err(Severity::BAD, "Comma before first value in object", ii);
				ii++;
				continue;
			}
			if (c == '}') {
				if (seenComma) err(Severity::JSON5, "Comma after last key-value pair of object", ii);
				ii++;
				return obj;
			}
			if (c == ']') {
				err(Severity::BAD, "Expected '}' at the end of an object, but found ']'", ii);
				if (seenComma) err(Severity::JSON5, "Comma after last key-value pair of object", ii);
				ii++;
				return obj;
			}
			size_t childCount = children.size();
			if (childCount > 0 && !seenComma) {
				err(Severity::BAD, "No comma after key-value pair " + std::to_string(childCount - 1) + " in object", ii);
				if (ii < len() - 1 && c == ':') {
					err(Severity::BAD, "':' found instead of comma after key-value pair", ii);
					ii++;
					consumeInsignificantChars();
					if (ii >= len()) break;
				}
			}
			size_t beforeKey = ii;
			std::string key;
			if (!parseKey(key) || fatal()) return obj;   // maybe a value of a parent array (missing '}')
			if (ii >= len()) break;
			if (inp[ii] == ':') ii++;
			else {
				if (!consumeInsignificantChars()) return obj;
				if (ii >= len()) break;
				char k = inp[ii];
				if (k == ':') ii++;
				else if (k == ',' || k == ']') {
					// maybe the "key" is a value of a parent array; back out
					err(Severity::BAD, std::string("Found '") + k + "' after key " + std::to_string(childCount) + " when colon expected", ii);
					ii = beforeKey;
					return obj;
				}
				else err(Severity::BAD, "No ':' between key " + std::to_string(childCount) + " and value " + std::to_string(childCount) + " of object", ii);
			}
			if (!consumeInsignificantChars()) return obj;
			if (ii >= len()) break;
			JP v = parseSomething(depth);
			children.set(key, v);
			if (fatal()) return obj;
			if (children.size() == childCount && o.allowDuplicateKeysLint)
				err(Severity::BAD, "Object has multiple of key \"" + key + "\"", ii);
			seenComma = false;
		}
		ii++;
		err(Severity::BAD, "Unterminated object", len() - 1);
		return obj;
	}

	JP parseSomething(int depth)
	{
		size_t startPos = ii;
		if (ii >= len()) {
			err(Severity::FATAL, "Unexpected end of file", len() - 1);
			return mkNull((int64_t)startPos);
		}
		char c = inp[ii];
		if (c == '"' || c == '\'') return parseString();
		if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == 'n' || c == 'I' || c == 'N' || c == '.' || c == 'i') return parseNumber();
		if (c == '[') return parseArray(depth + 1);
		if (c == '{') return parseObject(depth + 1);
		if (ii + 4 > len()) {
			err(Severity::FATAL, "No valid literal possible", ii);
			return mkNull((int64_t)startPos);
		}
		auto at = [&](const char* lit) { size_t n = strlen(lit); return ii + n <= len() && inp.compare(ii, n, lit) == 0; };
		if (c == 't') {
			if (at("true")) { ii += 4; return mkBool(true, (int64_t)startPos); }
			err(Severity::FATAL, "Expected literal starting with 't' to be true", ii + 1);
			return mkNull((int64_t)startPos);
		}
		if (c == 'f') {
			if (at("false")) { ii += 5; return mkBool(false, (int64_t)startPos); }
			err(Severity::FATAL, "Expected literal starting with 'f' to be false", ii + 1);
			return mkNull((int64_t)startPos);
		}
		if (c == 'T') {
			if (at("True")) { ii += 4; err(Severity::BAD, "True is not allowed in any JSON specification", ii); return mkBool(true, (int64_t)startPos); }
			err(Severity::FATAL, "Expected literal starting with 'T' to be True", ii + 1);
			return mkNull((int64_t)startPos);
		}
		if (c == 'F') {
			if (at("False")) { ii += 5; err(Severity::BAD, "False is not allowed in any JSON specification", ii); return mkBool(false, (int64_t)startPos); }
			err(Severity::FATAL, "Expected literal starting with 'F' to be False", ii + 1);
			return mkNull((int64_t)startPos);
		}
		if (c == 'u') {
			if (at("undefined")) { ii += 9; err(Severity::BAD, "undefined is not allowed in any JSON specification", startPos); }
			else err(Severity::FATAL, "Expected literal starting with 'u' to be undefined", ii + 1);
			return mkNull((int64_t)startPos);
		}
		size_t clen = (unsigned char)c < 0x80 ? 1 : (size_t)(g_utf8_next_char(inp.c_str() + ii) - (inp.c_str() + ii));
		err(Severity::FATAL, "Badly located character " + strToString(inp.substr(ii, clen), true), ii);
		return mkNull((int64_t)startPos);
	}
};

void finish(ParseResult& r, const Parser& p)
{
	r.fatal = p.state == Severity::FATAL;
	r.worst = p.state;
	r.endPos = (int64_t)std::min(p.ii, p.len());
	if (!r.json) r.json = mkNull();
}

}  // namespace

ParseResult parseJson(const std::string& text, const ParserOptions& opts, int64_t startPos)
{
	ParseResult r;
	Parser p(text, opts, r);
	p.ii = (size_t)startPos;
	if (text.empty() || p.ii >= text.size()) {
		p.err(Severity::FATAL, "No input", 0);
		finish(r, p);
		return r;
	}
	if (!p.consumeInsignificantChars()) { finish(r, p); return r; }
	if (p.ii >= text.size()) {
		p.err(Severity::FATAL, "Input is only whitespace and maybe comments", text.size() - 1);
		finish(r, p);
		return r;
	}
	r.json = p.parseSomething(0);
	size_t end = p.ii;
	if (!p.fatal() && p.consumeInsignificantChars() && p.ii < text.size())
		p.err(Severity::BAD, std::string("At end of valid JSON document, got ") + text[p.ii] + " instead of EOF", p.ii);
	finish(r, p);
	r.endPos = (int64_t)std::min(end, text.size());
	return r;
}

ParseResult parseJsonLines(const std::string& text, const ParserOptions& opts)
{
	ParseResult r;
	Parser p(text, opts, r);
	if (text.empty()) { p.err(Severity::FATAL, "No input", 0); finish(r, p); return r; }
	if (!p.consumeInsignificantChars()) { finish(r, p); return r; }
	if (p.ii >= text.size()) {
		p.err(Severity::FATAL, "Input is only whitespace and maybe comments", text.size() - 1);
		finish(r, p);
		return r;
	}
	JP arr = mkArr(0);
	r.json = arr;
	size_t lastII = 0, lineNum = 0;
	const char* notOne = "JSON Lines document does not contain exactly one JSON document per line";
	while (p.ii < text.size()) {
		JP json = p.parseSomething(0);
		size_t endOfLast = p.ii;
		p.consumeInsignificantChars();
		arr->arr.push_back(json);
		if (p.fatal()) break;
		size_t maxLast = std::min(p.ii, text.size());
		bool bad = false;
		for (; lastII < maxLast; lastII++) {
			if (text[lastII] == '\n') {
				if (lastII < endOfLast) {   // "[1,\n2]" is not JSON Lines, but "[1,2]\n" is fine
					p.err(Severity::FATAL, notOne, lastII);
					bad = true;
					break;
				}
				lineNum++;
			}
		}
		if (bad) break;
		if (!(lineNum == arr->arr.size() || (p.ii >= text.size() && lineNum == arr->arr.size() - 1))) {
			if (p.ii >= text.size()) p.ii = text.size() - 1;
			p.err(Severity::FATAL, notOne, p.ii);
			break;
		}
		if (!p.consumeInsignificantChars()) break;
	}
	finish(r, p);
	return r;
}

}  // namespace jt

// ================================================================ printing with comments
namespace jt {

namespace {

const size_t PPRINT_LINE = 79;

struct CommentPrinter {
	const std::vector<Comment>& comments;
	size_t ci = 0;
	const FormatOptions& o;
	std::string& sb;

	std::string dentOf(int depth) const
	{
		return o.useTabs ? std::string((size_t)(depth * o.indent), '\t') : std::string((size_t)(depth * o.indent), ' ');
	}

	// appends each comment that starts at or before `pos` on its own line
	void commentsBefore(int64_t pos, const std::string& dent)
	{
		for (; ci < comments.size(); ++ci) {
			const Comment& c = comments[ci];
			if (c.pos > pos) break;
			sb += dent;
			sb += c.isMultiline ? "/*" : "//";
			sb += c.content;
			if (c.isMultiline) sb += "*/";
			sb += o.eol;
		}
	}

	static int64_t maxPosition(const JNode& n)
	{
		int64_t m = n.position;
		if (n.type == ARR) for (auto& c : n.arr) m = std::max(m, maxPosition(*c));
		else if (n.type == OBJ) for (auto& kv : n.obj.items) m = std::max(m, maxPosition(*kv.second));
		return m;
	}

	std::vector<std::pair<std::string, JP>> orderedItems(const JNode& n) const
	{
		std::vector<std::pair<std::string, JP>> items = n.obj.items;
		if (o.sortKeys) {
			std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
				gchar* fa = g_utf8_casefold(a.first.c_str(), -1);
				gchar* fb = g_utf8_casefold(b.first.c_str(), -1);
				int c = strcmp(fa, fb);
				g_free(fa);
				g_free(fb);
				return c < 0;
			});
		}
		return items;
	}

	void compact(const JNode& n) { sb += toString(n, o.sortKeys, ": ", ", "); }

	void pretty(const JNode& n, int depth, bool pprint)
	{
		if (!n.isIterable()) { compact(n); return; }
		std::string dent = dentOf(depth), extra = dentOf(depth + 1);
		bool isObj = n.type == OBJ;
		sb += isObj ? '{' : '[';
		sb += o.eol;
		size_t count = n.length(), k = 0;
		auto child = [&](const JNode& v) {
			size_t maxLineEnd = sb.size() + PPRINT_LINE;
			return std::make_pair(maxLineEnd, &v);
		};
		if (isObj) {
			for (auto& kv : orderedItems(n)) {
				commentsBefore(kv.second->position, extra);
				size_t maxLineEnd = child(*kv.second).first;
				sb += extra;
				sb += strToString(kv.first, true);
				sb += ": ";
				if (pprint) pprintChild(*kv.second, depth + 1, maxLineEnd);
				else pretty(*kv.second, depth + 1, false);
				if (++k < count) sb += ',';
				sb += o.eol;
			}
		}
		else {
			for (auto& v : n.arr) {
				commentsBefore(v->position, extra);
				size_t maxLineEnd = sb.size() + PPRINT_LINE;
				sb += extra;
				if (pprint) pprintChild(*v, depth + 1, maxLineEnd);
				else pretty(*v, depth + 1, false);
				if (++k < count) sb += ',';
				sb += o.eol;
			}
		}
		sb += dent;
		sb += isObj ? '}' : ']';
	}

	// PPrint: compact if it fits on the line and contains no comments, else multi-line
	void pprintChild(const JNode& n, int depth, size_t maxLineEnd)
	{
		if (!n.isIterable()) { compact(n); return; }
		size_t limit = n.type == OBJ ? PPRINT_LINE / 8 : PPRINT_LINE / 3;
		if (n.length() <= limit) {
			int64_t nextComment = ci < comments.size() ? comments[ci].pos : INT64_MAX;
			std::string c = toString(n, o.sortKeys, ": ", ", ");
			if (maxPosition(n) < nextComment && sb.size() < maxLineEnd && sb.size() + c.size() < maxLineEnd) {
				sb += c;
				return;
			}
		}
		pretty(n, depth, true);
	}
};

}  // namespace

std::string formatWithComments(const JNode& n, std::vector<Comment> comments, const FormatOptions& o)
{
	std::stable_sort(comments.begin(), comments.end(), [](const Comment& a, const Comment& b) { return a.pos < b.pos; });
	std::string sb;
	CommentPrinter p{ comments, 0, o, sb };
	if (o.style == PrintStyle::Minimal || o.style == PrintStyle::Compact) {
		// all the comments first, then the JSON (non-minimal whitespace)
		p.commentsBefore(INT64_MAX, "");
		p.compact(n);
		return sb;
	}
	p.commentsBefore(n.position, "");
	p.pretty(n, 0, o.style == PrintStyle::PPrint);
	sb += o.eol;
	p.commentsBefore(INT64_MAX, "");
	return sb;
}

}  // namespace jt
