// JsonTools for Notepad++ for Linux: JSON node model (see jnode.h).
#include "jnode.h"
#include <glib.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace jt {

std::string dtypeName(Dtype t)
{
	switch (t) {
		case BOOL: return "boolean";
		case INT: return "integer";
		case FLOAT: return "number";
		case STR: return "string";
		case NUL: return "null";
		case ARR: return "array";
		case OBJ: return "object";
		case REGEX: return "regex";
		case SLICE: return "slice";
		default: return "unknown";
	}
}

// ---------------------------------------------------------------- Regex
Regex::Regex(const std::string& pat, bool ignoreCase) : pattern(pat)
{
	GError* err = nullptr;
	int flags = G_REGEX_MULTILINE;   // ^ and $ match at line starts/ends, as in JsonTools v7+
	if (ignoreCase) flags |= G_REGEX_CASELESS;
	re = g_regex_new(pat.c_str(), (GRegexCompileFlags)flags, (GRegexMatchFlags)0, &err);
	if (!re) {
		std::string msg = err ? err->message : "invalid regular expression";
		if (err) g_error_free(err);
		throw RemesPathException("Invalid regular expression " + pat + ": " + msg);
	}
}

Regex::~Regex()
{
	if (re) g_regex_unref(re);
}

bool Regex::isMatch(const std::string& s) const
{
	return g_regex_match_full(re, s.c_str(), (gssize)s.size(), 0, (GRegexMatchFlags)0, nullptr, nullptr);
}

bool Regex::search(const std::string& s, size_t& start, size_t& end, size_t from) const
{
	GMatchInfo* mi = nullptr;
	bool ok = g_regex_match_full(re, s.c_str(), (gssize)s.size(), (gint)from, (GRegexMatchFlags)0, &mi, nullptr);
	if (ok) {
		gint a = 0, b = 0;
		g_match_info_fetch_pos(mi, 0, &a, &b);
		start = (size_t)a;
		end = (size_t)b;
	}
	g_match_info_free(mi);
	return ok;
}

std::vector<std::vector<std::pair<int, int>>> Regex::findAll(const std::string& s) const
{
	std::vector<std::vector<std::pair<int, int>>> out;
	GMatchInfo* mi = nullptr;
	g_regex_match_full(re, s.c_str(), (gssize)s.size(), 0, (GRegexMatchFlags)0, &mi, nullptr);
	while (g_match_info_matches(mi)) {
		int n = g_match_info_get_match_count(mi);
		std::vector<std::pair<int, int>> groups;
		for (int g = 0; g < std::max(n, groupCount() + 1); ++g) {
			gint a = -1, b = -1;
			if (g < n) g_match_info_fetch_pos(mi, g, &a, &b);
			groups.push_back({a, b});
		}
		out.push_back(groups);
		if (!g_match_info_next(mi, nullptr)) break;
	}
	g_match_info_free(mi);
	return out;
}

int Regex::groupCount() const
{
	return g_regex_get_capture_count(re);
}

// ---------------------------------------------------------------- ObjMap
void ObjMap::set(const std::string& k, JP v)
{
	auto it = index.find(k);
	if (it != index.end()) { items[it->second].second = std::move(v); return; }
	index[k] = items.size();
	items.emplace_back(k, std::move(v));
}

bool ObjMap::remove(const std::string& k)
{
	auto it = index.find(k);
	if (it == index.end()) return false;
	size_t pos = it->second;
	items.erase(items.begin() + (long)pos);
	index.erase(it);
	for (auto& kv : index) if (kv.second > pos) --kv.second;
	return true;
}

// ---------------------------------------------------------------- construction
double JNode::asDouble() const
{
	switch (type) {
		case INT: return (double)i;
		case FLOAT: return d;
		case BOOL: return b ? 1.0 : 0.0;
		default: throw RemesPathException("Expected a number, got " + dtypeName(type));
	}
}

JP mkNull(int64_t pos) { auto n = std::make_shared<JNode>(); n->type = NUL; n->position = pos; return n; }
JP mkBool(bool v, int64_t pos) { auto n = std::make_shared<JNode>(); n->type = BOOL; n->b = v; n->position = pos; return n; }
JP mkInt(int64_t v, int64_t pos) { auto n = std::make_shared<JNode>(); n->type = INT; n->i = v; n->position = pos; return n; }
JP mkFloat(double v, int64_t pos) { auto n = std::make_shared<JNode>(); n->type = FLOAT; n->d = v; n->position = pos; return n; }
JP mkStr(const std::string& v, int64_t pos) { auto n = std::make_shared<JNode>(); n->type = STR; n->s = v; n->position = pos; return n; }
JP mkArr(int64_t pos) { auto n = std::make_shared<JNode>(); n->type = ARR; n->position = pos; return n; }
JP mkArr(std::vector<JP> items, int64_t pos) { auto n = mkArr(pos); n->arr = std::move(items); return n; }
JP mkObj(int64_t pos) { auto n = std::make_shared<JNode>(); n->type = OBJ; n->position = pos; return n; }
JP mkRegex(const std::string& pattern)
{
	auto n = std::make_shared<JNode>();
	n->type = REGEX;
	n->regex = std::make_shared<Regex>(pattern);
	n->s = pattern;
	return n;
}

JP copyNode(const JP& n)
{
	if (!n) return nullptr;
	auto c = std::make_shared<JNode>(*n);
	if (n->type == ARR) for (auto& x : c->arr) x = copyNode(x);
	else if (n->type == OBJ) for (auto& kv : c->obj.items) kv.second = copyNode(kv.second);
	return c;
}

void assignScalar(JNode& dst, const JNode& src)
{
	dst.type = src.type;
	dst.b = src.b;
	dst.i = src.i;
	dst.d = src.d;
	dst.s = src.s;
	dst.regex = src.regex;
}

// ---------------------------------------------------------------- comparison
int compare(const JNode& a, const JNode& bn)
{
	auto cmpd = [](double x, double y) { return x < y ? -1 : x > y ? 1 : (x == y ? 0 : (std::isnan(x) ? (std::isnan(y) ? 0 : -1) : 1)); };
	switch (a.type) {
		case STR:
			if (bn.type != STR) throw std::invalid_argument("Cannot compare strings to non-strings");
			return a.s < bn.s ? -1 : a.s > bn.s ? 1 : 0;
		case INT:
			if (bn.type == INT) return a.i < bn.i ? -1 : a.i > bn.i ? 1 : 0;
			// fallthrough
		case FLOAT:
		case BOOL:
			if (!(bn.type == INT || bn.type == FLOAT || bn.type == BOOL))
				throw std::invalid_argument("Can't compare numbers to non-numbers");
			return cmpd(a.asDouble(), bn.asDouble());
		case NUL:
			if (bn.type != NUL) throw std::invalid_argument("Cannot compare null to non-null");
			return 0;
		case ARR:
		case OBJ:
			throw std::invalid_argument("Cannot compare JArrays or JObjects");
		default:
			throw std::invalid_argument("Cannot compare JNodes of type " + dtypeName(a.type));
	}
}

bool equals(const JNode& a, const JNode& b)
{
	if (a.type == OBJ) {
		if (b.type != OBJ) throw std::invalid_argument("Cannot compare object to non-object");
		if (a.obj.size() != b.obj.size()) return false;
		for (auto& kv : a.obj.items) {
			JP o = b.obj.get(kv.first);
			if (!o || !equals(*kv.second, *o)) return false;
		}
		return true;
	}
	if (a.type == ARR) {
		if (b.type != ARR) throw std::invalid_argument("Cannot compare array to non-array");
		if (a.arr.size() != b.arr.size()) return false;
		for (size_t k = 0; k < a.arr.size(); ++k)
			if (!equals(*a.arr[k], *b.arr[k])) return false;
		return true;
	}
	if (a.type == REGEX || b.type == REGEX) return a.type == b.type && a.s == b.s;
	return compare(a, b) == 0;
}

bool tryEquals(const JNode& a, const JNode& b)
{
	try { return equals(a, b); } catch (const std::exception&) { return false; }
}

bool truthy(const JNode& n)
{
	switch (n.type) {
		case BOOL: return n.b;
		case INT: return n.i != 0;
		case FLOAT: return n.d != 0 && !std::isnan(n.d);
		case STR: return !n.s.empty();
		case ARR: return !n.arr.empty();
		case OBJ: return n.obj.size() != 0;
		default: return false;
	}
}

// ---------------------------------------------------------------- formatting
std::string doubleToString(double d)
{
	if (std::isnan(d)) return "NaN";
	if (std::isinf(d)) return d < 0 ? "-Infinity" : "Infinity";
	// shortest representation that round-trips (like .NET's "R")
	char buf[40];
	for (int prec = 1; prec <= 17; ++prec) {
		snprintf(buf, sizeof(buf), "%.*e", prec - 1, d);
		if (strtod(buf, nullptr) == d) break;
	}
	// buf = "-d.ddde+XX": rebuild in .NET's layout (scientific when exponent >= 15 or < -5)
	std::string sci = buf;
	size_t epos = sci.find('e');
	int exp10 = atoi(sci.c_str() + epos + 1);
	std::string mant = sci.substr(0, epos);
	bool neg = mant[0] == '-';
	if (neg) mant = mant.substr(1);
	std::string digits;
	for (char c : mant) if (c != '.') digits += c;
	while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
	std::string out;
	if (exp10 >= 15 || exp10 < -5) {
		out = digits.substr(0, 1);
		if (digits.size() > 1) out += "." + digits.substr(1);
		char eb[16];
		snprintf(eb, sizeof(eb), "E%c%02d", exp10 < 0 ? '-' : '+', std::abs(exp10));
		out += eb;
	}
	else if (exp10 < 0) {
		out = "0." + std::string((size_t)(-exp10 - 1), '0') + digits;
	}
	else {
		if ((int)digits.size() <= exp10 + 1) {
			out = digits + std::string((size_t)(exp10 + 1 - (int)digits.size()), '0') + ".0";
		}
		else {
			out = digits.substr(0, (size_t)exp10 + 1) + "." + digits.substr((size_t)exp10 + 1);
		}
	}
	return neg ? "-" + out : out;
}

std::string strToString(const std::string& s, bool quoted)
{
	std::string out;
	out.reserve(s.size() + 2);
	if (quoted) out += '"';
	for (unsigned char c : s) {
		switch (c) {
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			case '\b': out += "\\b"; break;
			case '\f': out += "\\f"; break;
			default:
				if (c < 0x20) {
					char b[8];
					snprintf(b, sizeof(b), "\\u%04X", c);
					out += b;
				}
				else out += (char)c;
		}
	}
	if (quoted) out += '"';
	return out;
}

namespace {

std::vector<const std::pair<std::string, JP>*> orderedItems(const JNode& n, bool sortKeys)
{
	std::vector<const std::pair<std::string, JP>*> v;
	for (auto& kv : n.obj.items) v.push_back(&kv);
	if (sortKeys) {
		// .NET's CurrentCultureIgnoreCase ordering, approximated: case-insensitive, then ordinal
		std::stable_sort(v.begin(), v.end(), [](auto* a, auto* b) {
			gchar* ka = g_utf8_casefold(a->first.c_str(), -1);
			gchar* kb = g_utf8_casefold(b->first.c_str(), -1);
			int c = strcmp(ka, kb);
			g_free(ka);
			g_free(kb);
			return c < 0;
		});
	}
	return v;
}

std::string scalarString(const JNode& n)
{
	switch (n.type) {
		case STR: return strToString(n.s, true);
		case FLOAT: return doubleToString(n.d);
		case INT: return std::to_string(n.i);
		case NUL: return "null";
		case BOOL: return n.b ? "true" : "false";
		case REGEX: return strToString(n.s, true);
		case SLICE: {
			std::string r;
			for (int k = 0; k < n.nslice; ++k) {
				if (k) r += ':';
				if (n.slHas[k]) r += std::to_string(n.sl[k]);
			}
			return r;
		}
		default: return "null";
	}
}

// compact form; returns false when the output would exceed maxEnd (PPrint uses this)
bool compactHelper(const JNode& n, bool sortKeys, const char* kvSep, const char* itemSep, std::string& out, size_t maxEnd)
{
	if (out.size() > maxEnd) return false;
	if (n.type == ARR) {
		out += '[';
		for (size_t k = 0; k < n.arr.size(); ++k) {
			if (k) out += itemSep;
			if (!compactHelper(*n.arr[k], sortKeys, kvSep, itemSep, out, maxEnd)) return false;
		}
		out += ']';
	}
	else if (n.type == OBJ) {
		out += '{';
		bool first = true;
		for (auto* kv : orderedItems(n, sortKeys)) {
			if (!first) out += itemSep;
			first = false;
			out += strToString(kv->first, true);
			out += kvSep;
			if (!compactHelper(*kv->second, sortKeys, kvSep, itemSep, out, maxEnd)) return false;
		}
		out += '}';
	}
	else out += scalarString(n);
	return out.size() <= maxEnd;
}

const size_t PPRINT_LINE_LENGTH = 79;

struct Printer {
	const FormatOptions& o;
	std::string out;
	explicit Printer(const FormatOptions& opt) : o(opt) {}
	std::string dent(int depth) const { return o.useTabs ? std::string((size_t)depth, '\t') : std::string((size_t)(depth * o.indent), ' '); }

	void pretty(const JNode& n, int depth, PrintStyle style)
	{
		if (!n.isIterable()) { out += scalarString(n); return; }
		std::string d = dent(depth), d1 = dent(depth + 1);
		bool isObj = n.type == OBJ;
		char open = isObj ? '{' : '[', close = isObj ? '}' : ']';
		if (style == PrintStyle::Whitesmith) { out += d; }
		out += open;
		out += o.eol;
		size_t count = n.length(), ctr = 0;
		auto child = [&](const JNode& v, const std::string* key) {
			size_t lineStart = out.size();
			if (style == PrintStyle::Whitesmith) {
				if (key) {
					out += d + strToString(*key, true) + ":";
					out += v.isIterable() ? o.eol : " ";
				}
				else if (!v.isIterable()) out += d;
				pretty(v, depth + 1, style);
			}
			else {
				out += d1;
				if (key) out += strToString(*key, true) + ": ";
				if (style == PrintStyle::PPrint) pprint(v, depth, lineStart + PPRINT_LINE_LENGTH);
				else pretty(v, depth + 1, style);
			}
			if (++ctr < count) out += ',';
			out += o.eol;
		};
		if (isObj) for (auto* kv : orderedItems(n, o.sortKeys)) child(*kv->second, &kv->first);
		else for (auto& v : n.arr) child(*v, nullptr);
		out += d;
		out += close;
	}

	void pprint(const JNode& v, int depth, size_t maxLineEnd)
	{
		if (!v.isIterable()) { out += scalarString(v); return; }
		size_t limit = v.type == OBJ ? PPRINT_LINE_LENGTH / 8 : PPRINT_LINE_LENGTH / 3;
		if (v.length() <= limit) {
			size_t og = out.size();
			if (compactHelper(v, o.sortKeys, ": ", ", ", out, maxLineEnd)) return;
			out.resize(og);
		}
		pretty(v, depth + 1, PrintStyle::PPrint);
	}
};

}  // namespace

std::string toString(const JNode& n, bool sortKeys, const char* kvSep, const char* itemSep)
{
	std::string out;
	compactHelper(n, sortKeys, kvSep, itemSep, out, SIZE_MAX);
	return out;
}

std::string format(const JNode& n, const FormatOptions& o)
{
	switch (o.style) {
		case PrintStyle::Minimal: return toString(n, o.sortKeys, ":", ",");
		case PrintStyle::Compact: return toString(n, o.sortKeys, ": ", ", ");
		default: {
			Printer p(o);
			p.pretty(n, 0, o.style);
			return p.out;
		}
	}
}

std::string valueOrToString(const JNode& n)
{
	return n.type == STR ? n.s : toString(n);
}

}  // namespace jt
