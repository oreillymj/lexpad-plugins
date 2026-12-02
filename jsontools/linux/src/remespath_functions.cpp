// JsonTools for Notepad++ for Linux: the RemesPath function library.
// Ports the functions of JsonTools' RemesPathFunctions.cs (Apache-2.0) with the same semantics.
// String lengths and indices count UTF-16 code units, as in the .NET original.
#include "remespath_internal.h"
#include "json_parser.h"
#include "tabularizer.h"
#include <glib.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace jt {
namespace rp {

namespace {

using Args = std::vector<Arg>;

const JP& A(Args& a, size_t k)
{
	static const JP nul = mkNull();
	return k < a.size() ? a[k].v : nul;
}

bool isNull(const JP& n) { return !n || n->type == NUL; }

// ---------------------------------------------------------------- UTF-16 helpers
std::u16string u16(const std::string& s)
{
	glong n = 0;
	gunichar2* w = g_utf8_to_utf16(s.c_str(), (glong)s.size(), nullptr, &n, nullptr);
	if (!w) return std::u16string();
	std::u16string r((const char16_t*)w, (size_t)n);
	g_free(w);
	return r;
}

std::string u8(const std::u16string& w)
{
	gchar* s = g_utf16_to_utf8((const gunichar2*)w.data(), (glong)w.size(), nullptr, nullptr, nullptr);
	if (!s) return std::string();
	std::string r(s);
	g_free(s);
	return r;
}

// UTF-16 index of a byte offset
int64_t u16Index(const std::string& s, size_t byteOff) { return (int64_t)utf16Len(s.substr(0, byteOff)); }

// ---------------------------------------------------------------- regex helpers
std::shared_ptr<Regex> argRegex(const JP& n, const char* fname)
{
	if (n->type == REGEX) return n->regex;
	if (n->type == STR) return std::make_shared<Regex>(n->s);
	fail(std::string(fname) + ": expected a regex or string, got " + dtypeName(n->type));
}

std::string groupStr(GMatchInfo* mi, const std::string& s, int g)
{
	gint a = -1, b = -1;
	if (!g_match_info_fetch_pos(mi, g, &a, &b) || a < 0) return "";
	return s.substr((size_t)a, (size_t)(b - a));
}

// calls f(matchInfo) for each non-overlapping match
template <class F>
void forEachMatch(const Regex& rx, const std::string& s, F f)
{
	GMatchInfo* mi = nullptr;
	g_regex_match_full(rx.re, s.c_str(), (gssize)s.size(), 0, (GRegexMatchFlags)0, &mi, nullptr);
	while (g_match_info_matches(mi)) {
		f(mi);
		if (!g_match_info_next(mi, nullptr)) break;
	}
	g_match_info_free(mi);
}

// .NET Regex.Split: pieces between matches, plus any captured groups
std::vector<std::string> regexSplit(const Regex& rx, const std::string& s)
{
	std::vector<std::string> out;
	size_t prev = 0;
	int groups = rx.groupCount();
	forEachMatch(rx, s, [&](GMatchInfo* mi) {
		gint a, b;
		g_match_info_fetch_pos(mi, 0, &a, &b);
		out.push_back(s.substr(prev, (size_t)a - prev));
		for (int g = 1; g <= groups; ++g) {
			gint ga = -1, gb = -1;
			if (g_match_info_fetch_pos(mi, g, &ga, &gb) && ga >= 0) out.push_back(s.substr((size_t)ga, (size_t)(gb - ga)));
		}
		prev = (size_t)b;
	});
	out.push_back(s.substr(prev));
	return out;
}

// expands a .NET-style replacement pattern ($1, ${name}, $$, $&, $`, $', $+, $_)
std::string expandReplacement(const std::string& repl, GMatchInfo* mi, const std::string& s, int groupCount)
{
	std::string out;
	for (size_t i = 0; i < repl.size(); ++i) {
		char c = repl[i];
		if (c != '$' || i + 1 >= repl.size()) { out += c; continue; }
		char d = repl[i + 1];
		if (d == '$') { out += '$'; ++i; continue; }
		if (d == '&') { out += groupStr(mi, s, 0); ++i; continue; }
		if (d == '`') { gint a, b; g_match_info_fetch_pos(mi, 0, &a, &b); out += s.substr(0, (size_t)a); ++i; continue; }
		if (d == '\'') { gint a, b; g_match_info_fetch_pos(mi, 0, &a, &b); out += s.substr((size_t)b); ++i; continue; }
		if (d == '_') { out += s; ++i; continue; }
		if (d == '+') { out += groupCount > 0 ? groupStr(mi, s, groupCount) : ""; ++i; continue; }
		if (isdigit((unsigned char)d)) {
			size_t e = i + 1;
			while (e < repl.size() && isdigit((unsigned char)repl[e])) ++e;
			// the longest digit prefix that is a valid group number
			size_t len = e - (i + 1);
			bool done = false;
			for (; len > 0; --len) {
				long g = strtol(repl.substr(i + 1, len).c_str(), nullptr, 10);
				if (g <= groupCount) { out += groupStr(mi, s, (int)g); i += len; done = true; break; }
			}
			if (!done) out += c;
			continue;
		}
		if (d == '{') {
			size_t close = repl.find('}', i + 2);
			if (close != std::string::npos) {
				std::string name = repl.substr(i + 2, close - i - 2);
				bool numeric = !name.empty() && name.find_first_not_of("0123456789") == std::string::npos;
				if (numeric && strtol(name.c_str(), nullptr, 10) <= groupCount) {
					out += groupStr(mi, s, (int)strtol(name.c_str(), nullptr, 10));
					i = close;
					continue;
				}
				if (!numeric) {
					gint a = -1, b = -1;
					if (g_match_info_fetch_named_pos(mi, name.c_str(), &a, &b)) {
						if (a >= 0) out += s.substr((size_t)a, (size_t)(b - a));
						i = close;
						continue;
					}
				}
			}
		}
		out += c;
	}
	return out;
}

// upstream's (INT) / (NUMBER) / (?:INT) / (?:NUMBER) regex shorthands
const char* CAPTURED_INT = "([+-]?(?:0x[\\da-fA-F]+|\\d+))";
const char* CAPTURED_NUMBER = "([+-]?(?:0x[\\da-fA-F]+|\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][+-]?\\d+)?)";
const char* NONCAPTURING_INT = "(?:[+-]?(?:0x[\\da-fA-F]+|\\d+))";
const char* NONCAPTURING_NUMBER = "(?:[+-]?(?:0x[\\da-fA-F]+|\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][+-]?\\d+)?)";

JP transformRegex(const JP& n)
{
	std::string pat = n->type == REGEX ? n->regex->pattern : n->s;
	std::string out;
	for (size_t i = 0; i < pat.size();) {
		bool escaped = i > 0 && pat[i - 1] == '\\';
		if (pat[i] == '(' && !escaped) {
			const char* rep = nullptr;
			size_t len = 0;
			if (pat.compare(i, 5, "(INT)") == 0) { rep = CAPTURED_INT; len = 5; }
			else if (pat.compare(i, 8, "(NUMBER)") == 0) { rep = CAPTURED_NUMBER; len = 8; }
			else if (pat.compare(i, 7, "(?:INT)") == 0) { rep = NONCAPTURING_INT; len = 7; }
			else if (pat.compare(i, 10, "(?:NUMBER)") == 0) { rep = NONCAPTURING_NUMBER; len = 10; }
			if (rep) { out += rep; i += len; continue; }
		}
		out += pat[i++];
	}
	return mkRegex(out);
}

// a number if the whole string is one (decimal, hex, leading/trailing dot, exponent), else the string
JP tryParseNumber(const std::string& s)
{
	static Regex numRe(std::string("^") + NONCAPTURING_NUMBER + "$");
	size_t p = 0;
	bool neg = false;
	if (!s.empty() && (s[0] == '+' || s[0] == '-')) { neg = s[0] == '-'; p = 1; }
	std::string rest = s.substr(p);
	if (rest == "NaN") return mkFloat(NAN);
	if (rest == "Infinity") return mkFloat(neg ? -INFINITY : INFINITY);
	if (s.empty() || s.find('\n') != std::string::npos || !numRe.isMatch(s)) return mkStr(s);
	if (s.compare(p, 2, "0x") == 0) {
		errno = 0;
		unsigned long long u = strtoull(s.c_str() + p + 2, nullptr, 16);
		if (errno == ERANGE || u > (unsigned long long)INT64_MAX) return mkStr(s);   // too big for a 64-bit integer
		int64_t v = (int64_t)u;
		return mkInt(neg ? -v : v);
	}
	if (s.find_first_of(".eE") != std::string::npos) return mkFloat(g_ascii_strtod(s.c_str(), nullptr));
	errno = 0;
	long long v = strtoll(s.c_str(), nullptr, 10);
	if (errno == ERANGE) return mkFloat(g_ascii_strtod(s.c_str(), nullptr));
	return mkInt(v);
}

bool parseDoubleStrict(const std::string& in, double& out)
{
	std::string s = in;
	while (!s.empty() && g_ascii_isspace(s.back())) s.pop_back();
	size_t b = 0;
	while (b < s.size() && g_ascii_isspace(s[b])) ++b;
	s = s.substr(b);
	if (s.empty()) return false;
	std::string t = s[0] == '+' || s[0] == '-' ? s.substr(1) : s;
	if (t == "Infinity" || t == "∞") { out = s[0] == '-' ? -INFINITY : INFINITY; return true; }
	if (t == "NaN") { out = NAN; return true; }
	if (t.empty() || !(isdigit((unsigned char)t[0]) || t[0] == '.')) return false;
	char* end = nullptr;
	out = g_ascii_strtod(s.c_str(), &end);
	return end && *end == 0;
}

double toDoubleConvert(const JNode& n, const char* fname)
{
	switch (n.type) {
		case INT: return (double)n.i;
		case FLOAT: return n.d;
		case BOOL: return n.b ? 1 : 0;
		case NUL: return 0;
		case STR: {
			double d;
			if (!parseDoubleStrict(n.s, d)) fail(std::string(fname) + ": could not convert string \"" + n.s + "\" to a number");
			return d;
		}
		default: fail(std::string(fname) + ": cannot convert a " + dtypeName(n.type) + " to a number");
	}
}

// .NET Convert.ToInt64(double): banker's rounding
int64_t roundToEven(double d)
{
	if (std::isnan(d) || std::isinf(d)) fail("Cannot convert NaN or Infinity to an integer");
	return (int64_t)std::nearbyint(d);
}

JP needArr(const JP& n, const char* fname, int argNum = 0)
{
	if (n->type != ARR) fail(std::string(fname) + ": argument " + std::to_string(argNum) + " must be an array, got " + dtypeName(n->type));
	return n;
}

JP needObj(const JP& n, const char* fname, int argNum = 0)
{
	if (n->type != OBJ) fail(std::string(fname) + ": argument " + std::to_string(argNum) + " must be an object, got " + dtypeName(n->type));
	return n;
}

const std::string& needStr(const JP& n, const char* fname, int argNum = 0)
{
	if (n->type != STR) fail(std::string(fname) + ": argument " + std::to_string(argNum) + " must be a string, got " + dtypeName(n->type));
	return n->s;
}

int64_t needInt(const JP& n, const char* fname, int argNum)
{
	if (n->type == INT) return n->i;
	if (n->type == BOOL) return n->b;
	fail(std::string(fname) + ": argument " + std::to_string(argNum) + " must be an integer, got " + dtypeName(n->type));
}

JP atIndex(const JP& arr, int64_t idx)
{
	if (arr->type != ARR) fail("Expected an array, got " + dtypeName(arr->type));
	int64_t L = (int64_t)arr->arr.size();
	int64_t k = idx < 0 ? idx + L : idx;
	if (k < 0 || k >= L) fail("Index " + std::to_string(idx) + " out of range for array of length " + std::to_string(L));
	return arr->arr[(size_t)k];
}

JP objKey(const JP& obj, const std::string& k)
{
	if (obj->type != OBJ) fail("Expected an object, got " + dtypeName(obj->type));
	JP v = obj->obj.get(k);
	if (!v) fail("Key \"" + k + "\" not found in object");
	return v;
}

bool cmpEq(const JNode& a, const JNode& b)
{
	try { return compare(a, b) == 0; }
	catch (const std::exception&) { return false; }
}

int cmpThrow(const JNode& a, const JNode& b)
{
	try { return compare(a, b); }
	catch (const std::invalid_argument& e) { fail(e.what()); }
}

// a key that distinguishes scalar values like .NET's boxed objects (1, 1.0 and true all differ)
std::string scalarKey(const JNode& n)
{
	switch (n.type) {
		case BOOL: return n.b ? "b1" : "b0";
		case INT: return "i" + std::to_string(n.i);
		case FLOAT: return "f" + doubleToString(n.d);
		case STR: return "s" + n.s;
		case NUL: return "n";
		default: fail("Expected a scalar, got " + dtypeName(n.type));
	}
}

JP copyScalar(const JNode& n)
{
	switch (n.type) {
		case BOOL: return mkBool(n.b);
		case INT: return mkInt(n.i);
		case FLOAT: return mkFloat(n.d);
		case STR: return mkStr(n.s);
		default: return mkNull();
	}
}

// upstream's Dtype.NUM is INT | FLOAT | BOOL
bool isNumOrBool(const JNode& n) { return n.type == INT || n.type == FLOAT || n.type == BOOL; }

double numOf(const JNode& n, const char* fname)
{
	if (!isNumOrBool(n)) fail(std::string("Function ") + fname + " requires an array of all numbers");
	return n.asDouble();
}

// stringify-style formatting (print style m/c/g/w/p)
JP formatWithStyle(const JNode& elt, Args& a, const char* fname)
{
	char style = isNull(A(a, 1)) ? 'm' : (A(a, 1)->type == STR && !A(a, 1)->s.empty() ? A(a, 1)->s[0] : '?');
	bool sortKeys = isNull(A(a, 2)) || (A(a, 2)->type == BOOL && A(a, 2)->b);
	FormatOptions fo;
	fo.sortKeys = sortKeys;
	fo.indent = 4;
	fo.eol = "\n";
	const JP& ind = A(a, 3);
	if (ind->type == INT) fo.indent = (int)ind->i;
	else if (ind->type == STR && !ind->s.empty() && ind->s[0] == '\t') { fo.indent = 1; fo.useTabs = true; }
	switch (style) {
		case 'm': return mkStr(toString(elt, sortKeys, ":", ","));
		case 'c': return mkStr(toString(elt, sortKeys));
		case 'g': fo.style = PrintStyle::Google; return mkStr(format(elt, fo));
		case 'w': fo.style = PrintStyle::Whitesmith; return mkStr(format(elt, fo));
		case 'p': fo.style = PrintStyle::PPrint; return mkStr(format(elt, fo));
		default: fail(std::string("print_style (2nd arg of ") + fname + ") must be one of \"mcgwp\"");
	}
}

// ---------------------------------------------------------------- s_fa / s_csv
enum class Header { SkipRowsAsArrays, IncludeRowsAsArrays, MapHeaderToRows, IncludeFullMatch };

std::string unquoteCsv(const std::string& s, char quote)
{
	if (quote && s.size() >= 2 && s[0] == quote) {
		std::string inner = s.substr(1, s.size() - 2), out;
		for (size_t i = 0; i < inner.size(); ++i) {
			out += inner[i];
			if (inner[i] == quote && i + 1 < inner.size() && inner[i + 1] == quote) ++i;
		}
		return out;
	}
	return s;
}

JP findAllHelper(const std::string& text, const Regex& rx, Args& a, size_t firstNumArg, const char* fname,
	int maxGroup, Header header, char quote)
{
	std::vector<int64_t> numCols;
	for (size_t k = firstNumArg; k < a.size(); ++k) {
		const JP& x = a[k].v;
		if (isNull(x)) continue;
		if (x->type != INT) fail(std::string("Arguments ") + std::to_string(firstNumArg) + " onward to " + fname + " must be integers");
		int64_t v = x->i;
		if (maxGroup >= 1 && v < 0) v += maxGroup;
		numCols.push_back(v);
	}
	int minGroup = header == Header::IncludeFullMatch ? 0 : 1;
	if (maxGroup < 0) {
		maxGroup = rx.groupCount();
		for (auto& c : numCols) if (c < 0) c += maxGroup;
	}
	std::sort(numCols.begin(), numCols.end());
	int nCols = minGroup >= maxGroup ? 1 : maxGroup + 1 - minGroup;
	auto evalItem = [&](const std::string& v, bool asNum) -> JP {
		if (asNum) {
			JP p = tryParseNumber(v);
			if (quote && p->type == STR && !p->s.empty() && p->s[0] == quote) p->s = unquoteCsv(p->s, quote);
			return p;
		}
		return mkStr(unquoteCsv(v, quote));
	};
	auto isNumCol = [&](int64_t c) { return std::binary_search(numCols.begin(), numCols.end(), c); };
	JP rows = mkArr();
	std::vector<std::string> hdr;
	bool first = true;
	forEachMatch(rx, text, [&](GMatchInfo* mi) {
		bool asRow = header == Header::IncludeRowsAsArrays || header == Header::IncludeFullMatch || !first;
		if (nCols == 1) {
			std::string v = maxGroup == 1 ? groupStr(mi, text, 1) : groupStr(mi, text, 0);
			if (first && header == Header::MapHeaderToRows) hdr = { unquoteCsv(v, quote) };
			if (asRow) {
				JP item = evalItem(v, !numCols.empty());
				if (header == Header::MapHeaderToRows) {
					JP o = mkObj();
					o->obj.set(hdr[0], item);
					rows->arr.push_back(o);
				}
				else rows->arr.push_back(item);
			}
		}
		else {
			if (first && header == Header::MapHeaderToRows)
				for (int g = minGroup; g <= maxGroup; ++g) hdr.push_back(unquoteCsv(groupStr(mi, text, g), quote));
			if (asRow) {
				if (header == Header::MapHeaderToRows) {
					JP o = mkObj();
					for (int g = minGroup; g <= maxGroup; ++g) o->obj.set(hdr[(size_t)(g - minGroup)], evalItem(groupStr(mi, text, g), isNumCol(g - minGroup)));
					rows->arr.push_back(o);
				}
				else {
					JP r = mkArr();
					for (int g = minGroup; g <= maxGroup; ++g) r->arr.push_back(evalItem(groupStr(mi, text, g), isNumCol(g - minGroup)));
					rows->arr.push_back(r);
				}
			}
		}
		first = false;
	});
	return rows;
}

std::string csvCleanChar(char c)
{
	if (c == '\t') return "\\t";
	char buf[2] = { c, 0 };
	gchar* e = g_regex_escape_string(buf, 1);
	std::string r(e);
	g_free(e);
	return r;
}

std::string csvRowRegex(int nColumns, char delim, const std::string& newline, char quote)
{
	std::string d = csvCleanChar(delim), q = csvCleanChar(quote), nl;
	if (newline == "\r" || newline == "\\r") nl = "\\r";
	else if (newline == "\n" || newline == "\\n") nl = "\\n";
	else if (newline == "\r\n" || newline == "\\r\\n") nl = "\\r\\n";
	else fail("newline must be one of [\\r\\n, \\r, \\n] or an escaped form of one of those");
	std::string col = "([^" + d + "\\r\\n" + q + "]*|" + q + "(?:[^" + q + "]|" + q + "{2})*" + q + ")";
	std::string out = "(?:\\A|(?<=" + nl + "))";
	for (int k = 0; k < nColumns - 1; ++k) out += col + d;
	out += col + "(?=\\Z|" + nl + ")";
	return out;
}

char firstChar(const JP& n, char dflt)
{
	return n->type == STR && !n->s.empty() ? n->s[0] : dflt;
}

// ---------------------------------------------------------------- group_by / pivot helpers
std::string groupKeyStr(const JNode& v) { return v.type == STR ? v.s : toString(v); }

JP groupBySingle(const JP& itbl, const JP& key)
{
	JP gb = mkObj();
	if (key->type != INT && key->type != STR) fail("group_by keys must be integers or strings (or an array thereof)");
	for (auto& child : itbl->arr) {
		JP v = key->type == INT ? atIndex(child, key->i) : objKey(child, key->s);
		std::string k = groupKeyStr(*v);
		JP g = gb->obj.get(k);
		if (!g) { g = mkArr(); gb->obj.set(k, g); }
		g->arr.push_back(child);
	}
	return gb;
}

JP groupByRec(const JP& itbl, const JP& keys, size_t idx)
{
	const JP& key = keys->arr[idx];
	if (idx == keys->arr.size() - 1) return groupBySingle(itbl, key);
	JP gb = groupBySingle(itbl, key);
	JP out = mkObj();
	for (auto& kv : gb->obj.items) out->obj.set(kv.first, groupByRec(kv.second, keys, idx + 1));
	return out;
}

void pathMapHelper(const JP& x, const std::string& path, JP& out)
{
	if (x->type == ARR) for (size_t k = 0; k < x->arr.size(); ++k) pathMapHelper(x->arr[k], path + "[" + std::to_string(k) + "]", out);
	else if (x->type == OBJ) for (auto& kv : x->obj.items) pathMapHelper(kv.second, path + formatKey(kv.first, 0), out);
	else out->obj.set(path, x);
}

void recurseUntilHelper(const JP& node, const Arg& fn, std::vector<JP>& results, int depth)
{
	if (depth > 512) return;
	try {
		JP r = fn.call(node);
		if (r->type == BOOL && r->b) { results.push_back(node); return; }
	}
	catch (const std::exception&) {}
	if (node->type == ARR) for (auto& c : node->arr) recurseUntilHelper(c, fn, results, depth + 1);
	else if (node->type == OBJ) for (auto& kv : node->obj.items) recurseUntilHelper(kv.second, fn, results, depth + 1);
}

// key of an element for sort_by / max_by / min_by
JP keyOf(const JP& x, const Arg& key)
{
	if (key.isFn()) return key.call(x);
	const JP& k = key.v;
	if (k->type == STR) return objKey(x, k->s);
	if (k->type == INT) return atIndex(x, k->i);
	fail("key must be a string, an integer or a function of @");
}

JP extremeBy(Args& a, bool wantMax, const char* fname)
{
	JP arr = needArr(A(a, 0), fname);
	if (arr->arr.empty()) return mkNull();
	JP best = mkNull();
	double bestVal = wantMax ? -INFINITY : INFINITY;
	for (auto& x : arr->arr) {
		JP kv = keyOf(x, a[1]);
		double v = toDoubleConvert(*kv, fname);
		if (wantMax ? v > bestVal : v < bestVal) { best = x; bestVal = v; }
	}
	return best;
}

std::string leftPad(const std::string& s, const std::string& padWith, int64_t padToLen, bool left)
{
	int64_t padLen = padToLen - (int64_t)utf16Len(s);
	int64_t unit = (int64_t)utf16Len(padWith);
	if (unit == 0) fail("pad string cannot be empty");
	int64_t count = padLen <= 0 ? 0 : (padLen + unit - 1) / unit;
	std::string pad;
	for (int64_t k = 0; k < count; ++k) pad += padWith;
	return left ? pad + s : s + pad;
}

JP sliceStr(const std::string& s, const JP& sl)
{
	std::u16string w = u16(s);
	if (sl->type == SLICE) {
		std::u16string r;
		for (size_t k : sliceIndices(*sl, w.size())) r += w[k];
		return mkStr(u8(r));
	}
	int64_t idx = needInt(sl, "s_slice", 1);
	int64_t L = (int64_t)w.size(), k = idx < 0 ? idx + L : idx;
	if (k < 0 || k >= L) fail("Index " + std::to_string(idx) + " out of range for string of length " + std::to_string(L));
	return mkStr(u8(w.substr((size_t)k, 1)));
}

double strToNum(const std::string& s)
{
	if (s.empty()) fail("num: could not convert \"\" to a number");
	char c0 = s[0];
	bool sign = c0 == '-' || c0 == '+';
	size_t xpos = sign ? 2 : 1;
	if (s.size() > xpos + 1 && s[xpos] == 'x') {
		double d = (double)strtoll(s.c_str() + xpos + 1, nullptr, 16);
		return c0 == '-' ? -d : d;
	}
	double d;
	if (!parseDoubleStrict(s, d)) fail("num: could not convert \"" + s + "\" to a number");
	return d;
}

// upstream's JsonLint.CharDisplay
std::string charDisplay(char c)
{
	switch (c) {
		case 0: return "'\\x00'";
		case '\t': return "'\\t'";
		case '\r': return "'\\r'";
		case '\n': return "'\\n'";
		case '\'': return "'\\''";
		default: return std::string("'") + c + "'";
	}
}

std::string parseErrorMessage(const ParseResult& pr, const std::string& text)
{
	(void)text;
	for (auto& l : pr.lint)
		if (l.severity == Severity::FATAL)
			return l.message + " at position " + std::to_string(l.pos) + " (char " + charDisplay(l.curChar) + ")";
	return pr.lint.empty() ? "parse error" : pr.lint.back().message;
}

// ---------------------------------------------------------------- the table
using FT = std::unordered_map<std::string, FuncDef>;

const unsigned ALL = ~0u;

void add(FT& t, const char* name, int mn, int mx, bool vec, unsigned lambdas, FnImpl f)
{
	t[name] = FuncDef{ name, mn, mx, vec, lambdas, false, std::move(f) };
}

FT buildTable()
{
	FT t;
	// ----- non-vectorized
	add(t, "add_items", 3, -1, false, 0, [](Args& a, Ctx&) {
		JP o = needObj(A(a, 0), "add_items");
		JP r = mkObj();
		for (auto& kv : o->obj.items) r->obj.set(kv.first, kv.second);
		for (size_t k = 1; k + 1 < a.size(); k += 2) {
			if (a[k].v->type != STR) fail("Even-numbered args to 'add_items' function (new keys) must be strings");
			r->obj.set(a[k].v->s, a[k + 1].v);
		}
		return r;
	});
	add(t, "all", 1, 1, false, 0, [](Args& a, Ctx&) {
		for (auto& x : needArr(A(a, 0), "all")->arr) {
			if (x->type != BOOL) fail("all: array must contain only booleans");
			if (!x->b) return mkBool(false);
		}
		return mkBool(true);
	});
	add(t, "any", 1, 1, false, 0, [](Args& a, Ctx&) {
		for (auto& x : needArr(A(a, 0), "any")->arr) {
			if (x->type != BOOL) fail("any: array must contain only booleans");
			if (x->b) return mkBool(true);
		}
		return mkBool(false);
	});
	add(t, "and", 2, -1, false, ALL, [](Args& a, Ctx&) {
		for (auto& x : a) if (!truthy(*x.force())) return mkBool(false);
		return mkBool(true);
	});
	add(t, "or", 2, -1, false, ALL, [](Args& a, Ctx&) {
		for (auto& x : a) if (truthy(*x.force())) return mkBool(true);
		return mkBool(false);
	});
	add(t, "append", 2, -1, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr(needArr(A(a, 0), "append")->arr);
		for (size_t k = 1; k < a.size(); ++k) r->arr.push_back(a[k].v);
		return r;
	});
	add(t, "at", 2, 2, false, 0, [](Args& a, Ctx&) -> JP {
		JP x = A(a, 0), ik = A(a, 1);
		if (x->type == ARR) {
			if (ik->type == ARR) {
				JP r = mkArr();
				for (auto& i : ik->arr) r->arr.push_back(atIndex(x, needInt(i, "at", 1)));
				return r;
			}
			return atIndex(x, needInt(ik, "at", 1));
		}
		if (x->type == OBJ) {
			if (ik->type == ARR) {
				JP r = mkArr();
				for (auto& k : ik->arr) r->arr.push_back(objKey(x, needStr(k, "at", 1)));
				return r;
			}
			return objKey(x, needStr(ik, "at", 1));
		}
		fail("at: first argument must be an array or object, got " + dtypeName(x->type));
	});
	auto mean = [](Args& a, Ctx&) {
		JP arr = needArr(A(a, 0), "mean");
		double tot = 0;
		for (auto& c : arr->arr) tot += numOf(*c, "Mean");
		return mkFloat(tot / (double)arr->arr.size());
	};
	add(t, "avg", 1, 1, false, 0, mean);
	add(t, "mean", 1, 1, false, 0, mean);
	add(t, "concat", 2, -1, false, 0, [](Args& a, Ctx&) -> JP {
		const char* msg = "All arguments to the 'concat' function must the same type - either arrays or objects";
		JP f = A(a, 0);
		if (f->type == ARR) {
			JP r = mkArr(f->arr);
			for (size_t k = 1; k < a.size(); ++k) {
				if (a[k].v->type != ARR) fail(msg);
				for (auto& x : a[k].v->arr) r->arr.push_back(x);
			}
			return r;
		}
		if (f->type == OBJ) {
			JP r = mkObj();
			for (auto& kv : f->obj.items) r->obj.set(kv.first, kv.second);
			for (size_t k = 1; k < a.size(); ++k) {
				if (a[k].v->type != OBJ) fail(msg);
				for (auto& kv : a[k].v->obj.items) r->obj.set(kv.first, kv.second);
			}
			return r;
		}
		fail(msg);
	});
	add(t, "csv_regex", 1, 4, false, 0, [](Args& a, Ctx&) {
		if (A(a, 0)->type != INT) fail("first arg to csv_regex must be integer");
		std::string nl = A(a, 2)->type == STR ? A(a, 2)->s : "\r\n";
		return mkRegex(csvRowRegex((int)A(a, 0)->i, firstChar(A(a, 1), ','), nl, firstChar(A(a, 3), '"')));
	});
	add(t, "dict", 1, 1, false, 0, [](Args& a, Ctx&) {
		JP r = mkObj();
		for (auto& pair : needArr(A(a, 0), "dict")->arr) {
			if (pair->type != ARR || pair->arr.size() < 2 || pair->arr[0]->type != STR)
				fail("The Dict function's argument must be an array of two-item subarrays where the first item of each subarray is a string.");
			r->obj.set(pair->arr[0]->s, pair->arr[1]);
		}
		return r;
	});
	add(t, "enumerate", 1, 1, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr();
		JP arr = needArr(A(a, 0), "enumerate");
		for (size_t k = 0; k < arr->arr.size(); ++k) r->arr.push_back(mkArr({ mkInt((int64_t)k), arr->arr[k] }));
		return r;
	});
	add(t, "flatten", 1, 2, false, 0, [](Args& a, Ctx&) {
		JP flat = needArr(A(a, 0), "flatten");
		int64_t iters = isNull(A(a, 1)) ? 1 : needInt(A(a, 1), "flatten", 1);
		for (int64_t k = 0; k < iters; ++k) {
			JP r = mkArr();
			for (auto& c : flat->arr) {
				if (c->type == ARR) for (auto& g : c->arr) r->arr.push_back(g);
				else r->arr.push_back(c);
			}
			flat = r;
		}
		return flat;
	});
	add(t, "group_by", 2, 2, false, 0, [](Args& a, Ctx&) {
		JP itbl = needArr(A(a, 0), "group_by");
		JP key = A(a, 1);
		if (key->type == ARR) {
			if (key->arr.empty()) fail("group_by: the array of keys cannot be empty");
			return groupByRec(itbl, key, 0);
		}
		return groupBySingle(itbl, key);
	});
	add(t, "in", 2, 2, false, 0, [](Args& a, Ctx&) -> JP {
		JP elt = A(a, 0), itbl = A(a, 1);
		if (itbl->type == ARR) {
			for (auto& n : itbl->arr) if (cmpEq(*n, *elt)) return mkBool(true);
			return mkBool(false);
		}
		if (itbl->type != OBJ) fail("in: second argument must be an array or object");
		if (elt->type != STR) fail("'in' function first argument must be string if second argument is an object.");
		return mkBool(itbl->obj.has(elt->s));
	});
	add(t, "index", 2, 3, false, 0, [](Args& a, Ctx&) -> JP {
		JP arr = needArr(A(a, 0), "index");
		bool rev = A(a, 2)->type == BOOL && A(a, 2)->b;
		long n = (long)arr->arr.size();
		for (long k = rev ? n - 1 : 0; rev ? k >= 0 : k < n; k += rev ? -1 : 1)
			if (cmpEq(*arr->arr[(size_t)k], *A(a, 1))) return mkInt(k);
		fail("Element " + toString(*A(a, 1)) + " not found in the array " + toString(*arr));
	});
	add(t, "items", 1, 1, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr();
		for (auto& kv : needObj(A(a, 0), "items")->obj.items) r->arr.push_back(mkArr({ mkStr(kv.first), kv.second }));
		return r;
	});
	add(t, "iterable", 1, 1, false, 0, [](Args& a, Ctx&) { return mkBool(A(a, 0)->isIterable()); });
	add(t, "keys", 1, 1, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr();
		for (auto& kv : needObj(A(a, 0), "keys")->obj.items) r->arr.push_back(mkStr(kv.first));
		return r;
	});
	add(t, "values", 1, 1, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr();
		for (auto& kv : needObj(A(a, 0), "values")->obj.items) r->arr.push_back(kv.second);
		return r;
	});
	add(t, "len", 1, 1, false, 0, [](Args& a, Ctx&) {
		if (!A(a, 0)->isIterable()) fail("len: argument must be an array or object, got " + dtypeName(A(a, 0)->type));
		return mkInt((int64_t)A(a, 0)->length());
	});
	add(t, "loop", 0, 0, false, 0, [](Args&, Ctx& ctx) { return mkInt(ctx.loopCounter); });
	add(t, "max", 1, 1, false, 0, [](Args& a, Ctx&) {
		double m = -INFINITY;
		for (auto& c : needArr(A(a, 0), "max")->arr) m = std::max(m, numOf(*c, "Max"));
		return mkFloat(m);
	});
	add(t, "min", 1, 1, false, 0, [](Args& a, Ctx&) {
		double m = INFINITY;
		for (auto& c : needArr(A(a, 0), "min")->arr) m = std::min(m, numOf(*c, "Min"));
		return mkFloat(m);
	});
	add(t, "sum", 1, 1, false, 0, [](Args& a, Ctx&) {
		double tot = 0;
		for (auto& c : needArr(A(a, 0), "sum")->arr) tot += numOf(*c, "Sum");
		return mkFloat(tot);
	});
	add(t, "max_by", 2, 2, false, 2, [](Args& a, Ctx&) { return extremeBy(a, true, "max_by"); });
	add(t, "min_by", 2, 2, false, 2, [](Args& a, Ctx&) { return extremeBy(a, false, "min_by"); });
	add(t, "path_map", 1, 1, false, 0, [](Args& a, Ctx&) {
		if (!A(a, 0)->isIterable()) fail("path_map: argument must be an array or object");
		JP out = mkObj();
		pathMapHelper(A(a, 0), "", out);
		return out;
	});
	add(t, "pivot", 3, -1, false, 0, [](Args& a, Ctx&) {
		JP arr = needArr(A(a, 0), "pivot");
		if (arr->arr.empty()) fail("First argument to Pivot must be a non-empty array");
		JP piv = mkObj();
		bool isArr = arr->arr[0]->type == ARR;
		if (!isArr && arr->arr[0]->type != OBJ) fail("First argument to Pivot must be an array of arrays or an array of objects");
		auto get = [&](const JP& row, const JP& k) { return isArr ? atIndex(row, needInt(k, "pivot", 1)) : objKey(row, needStr(k, "pivot", 1)); };
		for (auto& item : arr->arr) {
			std::string key = valueOrToString(*get(item, A(a, 1)));
			JP g = piv->obj.get(key);
			if (!g) { g = mkArr(); piv->obj.set(key, g); }
			g->arr.push_back(get(item, A(a, 2)));
		}
		size_t uniq = piv->obj.size();
		for (size_t k = 3; k < a.size(); ++k) {
			JP col = mkArr();
			for (size_t j = 0; j < arr->arr.size(); j += uniq) col->arr.push_back(get(arr->arr[j], a[k].v));
			piv->obj.set(isArr ? std::to_string(a[k].v->i) : a[k].v->s, col);
		}
		return piv;
	});
	add(t, "quantile", 2, 2, false, 0, [](Args& a, Ctx&) {
		std::vector<double> v;
		for (auto& c : needArr(A(a, 0), "quantile")->arr) v.push_back(numOf(*c, "Quantile"));
		double q = toNum(*A(a, 1), "quantile");
		std::sort(v.begin(), v.end());
		if (v.empty()) fail("Cannot find quantiles of an empty array");
		if (v.size() == 1) return mkFloat(v[0]);
		double ind = q * (double)(v.size() - 1);
		long lo = (long)std::floor(ind);
		if (lo < 0 || lo >= (long)v.size()) fail("quantile must be between 0 and 1");
		if (ind != lo) {
			if (lo + 1 >= (long)v.size()) fail("quantile must be between 0 and 1");
			double frac = ind - lo;
			return mkFloat(v[(size_t)lo + 1] * frac + v[(size_t)lo] * (1 - frac));
		}
		return mkFloat(v[(size_t)lo]);
	});
	add(t, "rand", 0, 0, false, 0, [](Args&, Ctx&) { return mkFloat(g_random_double()); });
	add(t, "randint", 1, 2, false, 0, [](Args& a, Ctx&) {
		if (A(a, 0)->type != INT) fail("both args to randint must be integers");
		int64_t s = A(a, 0)->i;
		if (isNull(A(a, 1))) {
			if (s <= 0) fail("randint: the upper bound must be positive");
			return mkInt(g_random_int_range(0, (gint32)s));
		}
		if (A(a, 1)->type != INT) fail("both args to randint must be integers");
		int64_t e = A(a, 1)->i;
		if (e <= s) fail("randint: start must be less than end");
		return mkInt(g_random_int_range((gint32)s, (gint32)e));
	});
	add(t, "range", 1, 3, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr();
		if (isNull(A(a, 0))) fail("First argument for range function cannot be null.");
		int64_t start = needInt(A(a, 0), "range", 0);
		bool hasEnd = !isNull(A(a, 1)), hasStep = !isNull(A(a, 2));
		int64_t end = hasEnd ? needInt(A(a, 1), "range", 1) : 0;
		int64_t step = hasStep ? needInt(A(a, 2), "range", 2) : 1;
		if (hasStep && step == 0) fail("Can't have a step size of 0 for the range function");
		if (!hasEnd) { for (int64_t i = 0; i < start; ++i) r->arr.push_back(mkInt(i)); }
		else if (!hasStep) { for (int64_t i = start; i < end; ++i) r->arr.push_back(mkInt(i)); }
		else if (start > end && step < 0) { for (int64_t i = start; i > end; i += step) r->arr.push_back(mkInt(i)); }
		else if (start < end && step > 0) { for (int64_t i = start; i < end; i += step) r->arr.push_back(mkInt(i)); }
		return r;
	});
	add(t, "recurse_until", 2, 2, false, 2, [](Args& a, Ctx&) {
		if (!a[1].isFn()) fail("recurse_until: second argument must be a function of @ that returns a boolean");
		std::vector<JP> res;
		recurseUntilHelper(A(a, 0), a[1], res, 0);
		return mkArr(res);
	});
	add(t, "s_cat", 1, -1, false, 0, [](Args& a, Ctx&) {
		std::string s;
		for (auto& x : a) s += valueOrToString(*x.v);
		return mkStr(s);
	});
	add(t, "s_join", 2, 2, false, 0, [](Args& a, Ctx&) {
		const std::string& sep = needStr(A(a, 0), "s_join");
		JP arr = needArr(A(a, 1), "s_join", 1);
		std::string s;
		for (size_t k = 0; k < arr->arr.size(); ++k) {
			if (arr->arr[k]->type != STR)
				fail("Element " + std::to_string(k) + " of the array had type " + dtypeName(arr->arr[k]->type) + ", but the array must contain only strings.");
			if (k) s += sep;
			s += arr->arr[k]->s;
		}
		return mkStr(s);
	});
	add(t, "set", 1, 1, false, 0, [](Args& a, Ctx&) {
		JP r = mkObj();
		for (auto& c : needArr(A(a, 0), "set")->arr) r->obj.set(valueOrToString(*c), mkNull());
		return r;
	});
	add(t, "sort_by", 2, 3, false, 2, [](Args& a, Ctx&) {
		JP arr = needArr(A(a, 0), "sort_by");
		std::vector<std::pair<JP, JP>> keyed;
		for (auto& x : arr->arr) keyed.push_back({ keyOf(x, a[1]), x });
		std::stable_sort(keyed.begin(), keyed.end(), [](const auto& p, const auto& q) { return cmpThrow(*p.first, *q.first) < 0; });
		JP r = mkArr();
		for (auto& kv : keyed) r->arr.push_back(kv.second);
		if (A(a, 2)->type == BOOL && A(a, 2)->b) std::reverse(r->arr.begin(), r->arr.end());
		return r;
	});
	add(t, "sorted", 1, 2, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr(needArr(A(a, 0), "sorted")->arr);
		std::stable_sort(r->arr.begin(), r->arr.end(), [](const JP& p, const JP& q) { return cmpThrow(*p, *q) < 0; });
		if (A(a, 1)->type == BOOL && A(a, 1)->b) std::reverse(r->arr.begin(), r->arr.end());
		return r;
	});
	add(t, "stringify", 1, 4, false, 0, [](Args& a, Ctx&) { return formatWithStyle(*A(a, 0), a, "stringify"); });
	add(t, "to_csv", 1, 4, false, 0, [](Args& a, Ctx&) {
		JP arr = needArr(A(a, 0), "to_csv");
		if (arr->arr.empty()) return mkStr("");
		char delim = firstChar(A(a, 1), ',');
		std::string nl = A(a, 2)->type == STR ? A(a, 2)->s : "\r\n";
		char quote = firstChar(A(a, 3), '"');
		std::string sb;
		size_t nCols = 0;
		const JP& firstRow = arr->arr[0];
		if (firstRow->type == OBJ) {
			size_t k = 0;
			for (auto& kv : firstRow->obj.items) {
				csvAppendQuoted(sb, kv.first, delim, quote);
				if (++k < firstRow->obj.size()) sb += delim;
			}
			sb += nl;
			for (auto& row : arr->arr) {
				if (row->type != OBJ) fail("to_csv: all rows must be objects if the first row is an object");
				size_t i = 0;
				for (auto& kv : row->obj.items) {
					csvAppendValue(sb, *kv.second, delim, quote, false);
					if (++i < row->obj.size()) sb += delim;
				}
				nCols = i;
				sb += nl;
			}
		}
		else {
			for (auto& row : arr->arr) {
				if (row->type != ARR) {
					csvAppendValue(sb, *row, delim, quote, false);
					sb += nl;
					nCols = 1;
					continue;
				}
				nCols = row->arr.size();
				for (size_t i = 0; i < nCols; ++i) {
					csvAppendValue(sb, *row->arr[i], delim, quote, false);
					if (i + 1 < nCols) sb += delim;
				}
				sb += nl;
			}
		}
		// no trailing newline for a 1-column CSV (it would read as an empty final row)
		if (nCols == 1) sb.erase(sb.size() - nl.size());
		return mkStr(sb);
	});
	add(t, "to_records", 1, 2, false, 0, [](Args& a, Ctx&) {
		char strat = firstChar(A(a, 1), 'd');
		TabStrategy s;
		switch (strat) {
			case 'd': s = TabStrategy::Default; break;
			case 'r': s = TabStrategy::FullRecursive; break;
			case 'n': s = TabStrategy::NoRecursion; break;
			case 's': s = TabStrategy::StringifyIterables; break;
			default: fail("ToRecords second arg must be either blank or one of\n'd': default\n'r': full recursive\n'n': no recursion\n's': stringify iterables\nSee the JSON to CSV form documentation.");
		}
		try { return buildTable(A(a, 0), s); }
		catch (const RemesPathException&) { throw; }
		catch (const std::exception& e) { fail(e.what()); }
	});
	add(t, "type", 1, 1, false, 0, [](Args& a, Ctx&) { return mkStr(dtypeName(A(a, 0)->type)); });
	add(t, "unique", 1, 2, false, 0, [](Args& a, Ctx&) {
		JP r = mkArr();
		std::unordered_set<std::string> seen;
		for (auto& v : needArr(A(a, 0), "unique")->arr) {
			if (!(v->type & SCALAR)) fail("First argument to unique must be an array of all scalars.");
			if (seen.insert(scalarKey(*v)).second) r->arr.push_back(copyScalar(*v));
		}
		if (A(a, 1)->type == BOOL && A(a, 1)->b)
			std::stable_sort(r->arr.begin(), r->arr.end(), [](const JP& p, const JP& q) { return cmpThrow(*p, *q) < 0; });
		return r;
	});
	add(t, "value_counts", 1, 2, false, 0, [](Args& a, Ctx&) {
		std::vector<std::pair<JP, int64_t>> counts;
		std::unordered_map<std::string, size_t> idx;
		for (auto& v : needArr(A(a, 0), "value_counts")->arr) {
			if (v->type == NUL || v->isIterable()) fail("Can't count occurrences of objects with null values");
			std::string k = scalarKey(*v);
			auto it = idx.find(k);
			if (it == idx.end()) { idx[k] = counts.size(); counts.push_back({ copyScalar(*v), 1 }); }
			else counts[it->second].second++;
		}
		if (A(a, 1)->type == BOOL && A(a, 1)->b) {
			std::stable_sort(counts.begin(), counts.end(), [](const auto& p, const auto& q) { return p.second < q.second; });
			std::reverse(counts.begin(), counts.end());
		}
		JP r = mkArr();
		for (auto& c : counts) r->arr.push_back(mkArr({ c.first, mkInt(c.second) }));
		return r;
	});
	add(t, "zip", 2, -1, false, 0, [](Args& a, Ctx&) {
		JP first = needArr(A(a, 0), "zip");
		size_t n = first->arr.size();
		for (auto& x : a) if (x.v->type != ARR || x.v->arr.size() != n) fail("The `zip` function expects all input arrays to have equal length");
		JP r = mkArr();
		for (size_t i = 0; i < n; ++i) {
			JP row = mkArr();
			for (auto& x : a) row->arr.push_back(x.v->arr[i]);
			r->arr.push_back(row);
		}
		return r;
	});

	// ----- vectorized
	add(t, "abs", 1, 1, true, 0, [](Args& a, Ctx&) -> JP {
		const JP& v = A(a, 0);
		if (v->type == INT) return mkInt(v->i < 0 ? -v->i : v->i);
		if (v->type == BOOL) return mkInt(v->b);
		if (v->type == FLOAT) return mkFloat(std::fabs(v->d));
		fail("abs: argument must be a number, got " + dtypeName(v->type));
	});
	add(t, "bool", 1, 1, true, 0, [](Args& a, Ctx&) { return mkBool(truthy(*A(a, 0))); });
	add(t, "float", 1, 1, true, 0, [](Args& a, Ctx&) {
		const JP& v = A(a, 0);
		if (v->type == STR) {
			double d;
			if (!parseDoubleStrict(v->s, d)) fail("float: could not convert \"" + v->s + "\" to a number");
			return mkFloat(d);
		}
		return mkFloat(toDoubleConvert(*v, "float"));
	});
	add(t, "ifelse", 3, 3, true, 6, [](Args& a, Ctx&) { return truthy(*A(a, 0)) ? a[1].force() : a[2].force(); });
	add(t, "int", 1, 1, true, 0, [](Args& a, Ctx&) -> JP {
		const JP& v = A(a, 0);
		switch (v->type) {
			case INT: return mkInt(v->i);
			case BOOL: return mkInt(v->b);
			case NUL: return mkInt(0);
			case FLOAT: return mkInt(roundToEven(v->d));
			case STR: {
				std::string s = v->s;
				while (!s.empty() && g_ascii_isspace(s.back())) s.pop_back();
				size_t b = 0;
				while (b < s.size() && g_ascii_isspace(s[b])) ++b;
				s = s.substr(b);
				char* end = nullptr;
				errno = 0;
				long long r = s.empty() ? 0 : strtoll(s.c_str(), &end, 10);
				if (s.empty() || !end || *end || errno == ERANGE || s[0] == ' ') fail("int: could not convert \"" + v->s + "\" to an integer");
				return mkInt(r);
			}
			default: fail("int: cannot convert a " + dtypeName(v->type) + " to an integer");
		}
	});
	add(t, "is_expr", 1, 1, true, 0, [](Args& a, Ctx&) { return mkBool(A(a, 0)->isIterable()); });
	add(t, "is_num", 1, 1, true, 0, [](Args& a, Ctx&) { return mkBool(isNumOrBool(*A(a, 0))); });
	add(t, "is_str", 1, 1, true, 0, [](Args& a, Ctx&) { return mkBool(A(a, 0)->type == STR); });
	add(t, "isnull", 1, 1, true, 0, [](Args& a, Ctx&) { return mkBool(A(a, 0)->type == NUL); });
	add(t, "isna", 1, 1, true, 0, [](Args& a, Ctx&) { return mkBool(std::isnan(toDoubleConvert(*A(a, 0), "isna"))); });
	add(t, "log", 1, 2, true, 0, [](Args& a, Ctx&) {
		if (!A(a, 0)->isNum()) fail("log: argument must be a number, got " + dtypeName(A(a, 0)->type));
		double x = A(a, 0)->asDouble();
		if (isNull(A(a, 1))) return mkFloat(std::log(x));
		return mkFloat(std::log(x) / std::log(toNum(*A(a, 1), "log base")));
	});
	add(t, "log2", 1, 1, true, 0, [](Args& a, Ctx&) {
		if (!A(a, 0)->isNum()) fail("log2: argument must be a number, got " + dtypeName(A(a, 0)->type));
		return mkFloat(std::log(A(a, 0)->asDouble()) / std::log(2.0));
	});
	add(t, "num", 1, 1, true, 0, [](Args& a, Ctx&) {
		const JP& v = A(a, 0);
		if (v->type == STR) return mkFloat(strToNum(v->s));
		return mkFloat(toDoubleConvert(*v, "num"));
	});
	add(t, "parse", 1, 1, true, 0, [](Args& a, Ctx&) {
		ParserOptions po;
		po.loggerLevel = Severity::JSON5;
		const std::string& text = needStr(A(a, 0), "parse");
		ParseResult pr = parseJson(text, po);
		JP r = mkObj();
		if (pr.fatal || !pr.json) r->obj.set("error", mkStr(parseErrorMessage(pr, text)));
		else r->obj.set("result", pr.json);
		return r;
	});
	add(t, "round", 1, 2, true, 0, [](Args& a, Ctx&) -> JP {
		const JP& v = A(a, 0);
		if (v->type == INT) return mkInt(v->i);
		if (v->type == FLOAT) {
			if (isNull(A(a, 1))) return mkInt(roundToEven(v->d));
			int64_t digits = needInt(A(a, 1), "round", 1);
			double scale = std::pow(10.0, (double)digits);
			double r = std::nearbyint(v->d * scale) / scale;
			// prefer the shortest representation (e.g. 2.675 rounded to 2 digits is 2.68 in .NET)
			char buf[64];
			snprintf(buf, sizeof buf, "%.*f", (int)std::max<int64_t>(0, std::min<int64_t>(digits, 15)), r);
			return mkFloat(g_ascii_strtod(buf, nullptr));
		}
		fail("round: argument must be a number, got " + dtypeName(v->type));
	});
	add(t, "s_count", 2, 2, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_count");
		auto rx = argRegex(A(a, 1), "s_count");
		int64_t n = 0;
		forEachMatch(*rx, s, [&](GMatchInfo*) { ++n; });
		return mkInt(n);
	});
	add(t, "s_csv", 2, -1, true, 0, [](Args& a, Ctx&) {
		const std::string& text = needStr(A(a, 0), "s_csv");
		if (A(a, 1)->type != INT) fail("s_csv: argument 1 (number of columns) must be an integer");
		int nCols = (int)A(a, 1)->i;
		char delim = firstChar(A(a, 2), ',');
		std::string nl = A(a, 3)->type == STR ? A(a, 3)->s : "\r\n";
		char quote = firstChar(A(a, 4), '"');
		std::string hh = A(a, 5)->type == STR ? A(a, 5)->s : "n";
		Header h;
		if (hh == "n") h = Header::SkipRowsAsArrays;
		else if (hh == "h") h = Header::IncludeRowsAsArrays;
		else if (hh == "d") h = Header::MapHeaderToRows;
		else fail("header_handling (6th argument, default 'n') must be 'n' (no header, rows as arrays), 'h' (include header, rows as arrays), or 'd' (rows as objects with header as keys)");
		Regex rx(csvRowRegex(nCols, delim, nl, quote));
		return findAllHelper(text, rx, a, 6, "s_csv", nCols, h, quote);
	});
	add(t, "s_fa", 2, -1, true, 0, [](Args& a, Ctx&) {
		const std::string& text = needStr(A(a, 0), "s_fa");
		if (!(A(a, 1)->type & STR_OR_REGEX)) fail("s_fa: argument 1 must be a regex or string");
		JP rx = transformRegex(A(a, 1));
		bool full = A(a, 2)->type == BOOL && A(a, 2)->b;
		return findAllHelper(text, *rx->regex, a, 3, "s_fa", -1, full ? Header::IncludeFullMatch : Header::IncludeRowsAsArrays, 0);
	});
	add(t, "s_find", 2, 2, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_find");
		if (A(a, 1)->type != REGEX) fail("s_find: argument 1 must be a regex");
		JP r = mkArr();
		forEachMatch(*A(a, 1)->regex, s, [&](GMatchInfo* mi) { r->arr.push_back(mkStr(groupStr(mi, s, 0))); });
		return r;
	});
	add(t, "s_format", 1, 5, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_format");
		bool rememberComments = A(a, 4)->type == BOOL && A(a, 4)->b;
		ParserOptions po;
		po.loggerLevel = Severity::JSON5;
		po.rememberComments = rememberComments;
		ParseResult pr = parseJson(s, po);
		if (pr.fatal || !pr.json) return mkStr(s);
		if (!rememberComments) return formatWithStyle(*pr.json, a, "s_format");
		char style = isNull(A(a, 1)) ? 'm' : firstChar(A(a, 1), '?');
		FormatOptions fo;
		fo.sortKeys = isNull(A(a, 2)) || (A(a, 2)->type == BOOL && A(a, 2)->b);
		fo.eol = "\n";
		const JP& ind = A(a, 3);
		if (ind->type == INT) fo.indent = (int)ind->i;
		else if (ind->type == STR && !ind->s.empty() && ind->s[0] == '\t') { fo.indent = 1; fo.useTabs = true; }
		switch (style) {
			case 'm': case 'c': fo.style = PrintStyle::Compact; break;
			case 'g': case 'w': fo.style = PrintStyle::Google; break;
			case 'p': fo.style = PrintStyle::PPrint; break;
			default: fail("print_style (2nd arg of s_format) must be one of \"mcgwp\"");
		}
		return mkStr(formatWithComments(*pr.json, pr.comments, fo));
	});
	add(t, "s_index", 2, 2, true, 0, [](Args& a, Ctx&) -> JP {
		const std::string& s = needStr(A(a, 0), "s_index");
		const JP& f = A(a, 1);
		if (f->type == STR) {
			size_t p = s.find(f->s);
			if (p == std::string::npos) fail("s_index(s, toFind) couldn't find substring toFind in string s");
			return mkInt(u16Index(s, p));
		}
		if (f->type == REGEX) {
			size_t ms, me;
			if (!f->regex->search(s, ms, me)) fail("s_index(s, toFind) couldn't match regex toFind in string s");
			return mkInt(u16Index(s, ms));
		}
		fail("s_index: argument 1 must be a string or regex");
	});
	add(t, "s_len", 1, 1, true, 0, [](Args& a, Ctx&) { return mkInt((int64_t)utf16Len(needStr(A(a, 0), "s_len"))); });
	add(t, "s_lines", 1, 1, true, 0, [](Args& a, Ctx&) {
		static Regex nl("\\r\\n?|\\n");
		JP r = mkArr();
		for (auto& line : regexSplit(nl, needStr(A(a, 0), "s_lines"))) r->arr.push_back(mkStr(line));
		return r;
	});
	add(t, "s_lower", 1, 1, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_lower");
		gchar* l = g_utf8_strdown(s.c_str(), (gssize)s.size());
		JP r = mkStr(l);
		g_free(l);
		return r;
	});
	add(t, "s_upper", 1, 1, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_upper");
		gchar* u = g_utf8_strup(s.c_str(), (gssize)s.size());
		JP r = mkStr(u);
		g_free(u);
		return r;
	});
	add(t, "s_lpad", 3, 3, true, 0, [](Args& a, Ctx&) {
		return mkStr(leftPad(needStr(A(a, 0), "s_lpad"), needStr(A(a, 1), "s_lpad", 1), needInt(A(a, 2), "s_lpad", 2), true));
	});
	add(t, "s_rpad", 3, 3, true, 0, [](Args& a, Ctx&) {
		return mkStr(leftPad(needStr(A(a, 0), "s_rpad"), needStr(A(a, 1), "s_rpad", 1), needInt(A(a, 2), "s_rpad", 2), false));
	});
	add(t, "s_mul", 2, 2, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_mul");
		int64_t n = needInt(A(a, 1), "s_mul", 1);
		std::string r;
		for (int64_t k = 0; k < n; ++k) r += s;
		return mkStr(r);
	});
	add(t, "s_slice", 2, 2, true, 0, [](Args& a, Ctx&) { return sliceStr(needStr(A(a, 0), "s_slice"), A(a, 1)); });
	add(t, "s_split", 1, 2, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_split");
		static Regex ws("\\s+");
		std::vector<std::string> parts;
		if (isNull(A(a, 1))) parts = regexSplit(ws, s);
		else parts = regexSplit(*argRegex(A(a, 1), "s_split"), s);
		JP r = mkArr();
		for (auto& p : parts) r->arr.push_back(mkStr(p));
		return r;
	});
	add(t, "s_strip", 1, 1, true, 0, [](Args& a, Ctx&) {
		const std::string& s = needStr(A(a, 0), "s_strip");
		const char* b = s.c_str();
		const char* e = b + s.size();
		while (b < e && g_unichar_isspace(g_utf8_get_char(b))) b = g_utf8_next_char(b);
		while (e > b) {
			const char* p = g_utf8_find_prev_char(b, e);
			if (!p || !g_unichar_isspace(g_utf8_get_char(p))) break;
			e = p;
		}
		return mkStr(std::string(b, e));
	});
	add(t, "s_sub", 3, 3, true, 4, [](Args& a, Ctx& ctx) -> JP {
		const std::string& val = needStr(A(a, 0), "s_sub");
		const JP& toReplace = A(a, 1);
		if (toReplace->type == REGEX) {
			JP rxn = transformRegex(toReplace);
			const Regex& rx = *rxn->regex;
			int groups = rx.groupCount();
			std::string out;
			size_t prev = 0;
			if (a[2].isFn()) {
				int64_t saved = ctx.loopCounter;
				ctx.loopCounter = 0;
				try {
					forEachMatch(rx, val, [&](GMatchInfo* mi) {
						gint ms, me;
						g_match_info_fetch_pos(mi, 0, &ms, &me);
						JP matchArr = mkArr();
						for (int g = 0; g <= groups; ++g) matchArr->arr.push_back(mkStr(groupStr(mi, val, g)));
						int64_t before = ctx.loopCounter;
						ctx.loopCounter = before + 1;
						JP rep = a[2].call(matchArr);
						if (rep->type != STR) fail("s_sub: the replacement function must return a string, got " + dtypeName(rep->type));
						out += val.substr(prev, (size_t)ms - prev);
						out += rep->s;
						prev = (size_t)me;
					});
				}
				catch (...) { ctx.loopCounter = saved; throw; }
				ctx.loopCounter = saved;
			}
			else {
				const std::string& repl = needStr(A(a, 2), "s_sub", 2);
				forEachMatch(rx, val, [&](GMatchInfo* mi) {
					gint ms, me;
					g_match_info_fetch_pos(mi, 0, &ms, &me);
					out += val.substr(prev, (size_t)ms - prev);
					out += expandReplacement(repl, mi, val, groups);
					prev = (size_t)me;
				});
			}
			out += val.substr(prev);
			return mkStr(out);
		}
		const std::string& from = needStr(toReplace, "s_sub", 1);
		if (a[2].isFn()) fail("s_sub: a function replacement requires a regex as the second argument");
		const std::string& to = needStr(A(a, 2), "s_sub", 2);
		if (from.empty()) fail("s_sub: the string to replace cannot be empty");
		std::string out;
		size_t p = 0, q;
		while ((q = val.find(from, p)) != std::string::npos) { out += val.substr(p, q - p); out += to; p = q + from.size(); }
		out += val.substr(p);
		return mkStr(out);
	});
	add(t, "str", 1, 1, true, 0, [](Args& a, Ctx&) { return mkStr(valueOrToString(*A(a, 0))); });
	add(t, "zfill", 2, 2, true, 0, [](Args& a, Ctx&) {
		std::string s = valueOrToString(*A(a, 0));
		int64_t n = needInt(A(a, 1), "zfill", 1);
		int64_t len = (int64_t)utf16Len(s);
		if (len < n) s = std::string((size_t)(n - len), '0') + s;
		return mkStr(s);
	});
	return t;
}

}  // namespace

const FuncDef* findFunction(const std::string& name)
{
	static const FT table = buildTable();
	auto it = table.find(name);
	return it == table.end() ? nullptr : &it->second;
}

}  // namespace rp
}  // namespace jt
