// JsonTools for Notepad++ for Linux: RemesPath lexer, parser and evaluator (see remespath.h).
#include "remespath_internal.h"
#include "json_parser.h"
#include <glib.h>
#include <cmath>
#include <cstring>
#include <set>

namespace jt {
namespace rp {

[[noreturn]] void fail(const std::string& msg) { throw RemesPathException(msg); }

// ================================================================ lexer
enum class TK { Node, Uqs, Binop, Delim, Arrow, Cur, FStr, End };

struct Tok {
	TK k;
	JP node;              // Node
	std::string s;        // Uqs name, Binop op, FStr raw text
	char d = 0;           // Delim
	size_t pos = 0;
};

namespace {

bool isUqsStart(unsigned char c) { return c == '_' || c == '$' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80; }
bool isUqsChar(unsigned char c) { return isUqsStart(c) || (c >= '0' && c <= '9'); }
bool isUEscape(const std::string& q, size_t i)
{
	if (i + 6 > q.size() || q[i] != '\\' || q[i + 1] != 'u') return false;
	for (size_t k = i + 2; k < i + 6; ++k) if (!isxdigit((unsigned char)q[k])) return false;
	return true;
}

std::string unescapeBacktick(const std::string& raw)
{
	std::string out;
	bool esc = false;
	for (char c : raw) {
		if (c == '\\') {
			if (esc) out += '\\';
			esc = !esc;
		}
		else if (esc) {
			if (c == '`') out += '`';
			else if (c == 'r') out += '\r';
			else if (c == 'n') out += '\n';
			else if (c == 't') out += '\t';
			else { out += '\\'; out += c; }
			esc = false;
		}
		else out += c;
	}
	if (esc) out += '\\';
	return out;
}

std::vector<Tok> tokenize(const std::string& q)
{
	std::vector<Tok> toks;
	size_t i = 0, n = q.size();
	while (i < n) {
		unsigned char c = (unsigned char)q[i];
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++i; continue; }
		Tok t;
		t.pos = i;
		if (c == '#') { while (i < n && q[i] != '\n') ++i; continue; }
		if (c == '@') { t.k = TK::Cur; toks.push_back(t); ++i; continue; }
		if (c == '0' && i + 2 < n && (q[i + 1] == 'x') && isxdigit((unsigned char)q[i + 2])) {
			size_t s = i + 2, e = s;
			while (e < n && isxdigit((unsigned char)q[e])) ++e;
			t.k = TK::Node;
			t.node = mkInt((int64_t)strtoull(q.substr(s, e - s).c_str(), nullptr, 16));
			toks.push_back(t);
			i = e;
			continue;
		}
		if (isdigit(c) || (c == '.' && i + 1 < n && isdigit((unsigned char)q[i + 1]))) {
			size_t s = i;
			bool isFloat = false;
			if (c == '.') {
				isFloat = true;
				++i;
				while (i < n && isdigit((unsigned char)q[i])) ++i;
			}
			else {
				if (c == '0') ++i;
				else while (i < n && isdigit((unsigned char)q[i])) ++i;
				if (i < n && q[i] == '.') { isFloat = true; ++i; while (i < n && isdigit((unsigned char)q[i])) ++i; }
			}
			if (i < n && (q[i] == 'e' || q[i] == 'E')) {
				size_t e = i + 1;
				if (e < n && (q[e] == '+' || q[e] == '-')) ++e;
				if (e < n && isdigit((unsigned char)q[e])) {
					isFloat = true;
					i = e;
					while (i < n && isdigit((unsigned char)q[i])) ++i;
				}
			}
			std::string num = q.substr(s, i - s);
			t.k = TK::Node;
			if (!isFloat) {
				errno = 0;
				long long v = strtoll(num.c_str(), nullptr, 10);
				t.node = errno == ERANGE ? mkFloat(strtod(num.c_str(), nullptr)) : mkInt(v);
			}
			else t.node = mkFloat(strtod(num.c_str(), nullptr));
			toks.push_back(t);
			continue;
		}
		if (c == '-' && i + 1 < n && q[i + 1] == '>') { t.k = TK::Arrow; toks.push_back(t); i += 2; continue; }
		// binops (longest first)
		static const char* ops[] = { "=~", "==", "!=", "<=", ">=", "//", "**", "&", "|", "^", "<", ">", "+", "-", "/", "%", "*" };
		bool matched = false;
		for (const char* op : ops) {
			size_t L = strlen(op);
			if (q.compare(i, L, op) == 0) {
				t.k = TK::Binop;
				t.s = op;
				toks.push_back(t);
				i += L;
				matched = true;
				break;
			}
		}
		if (matched) continue;
		if (strchr(",[](){}.:=!;", (int)c)) { t.k = TK::Delim; t.d = (char)c; toks.push_back(t); ++i; continue; }
		// backtick strings, optionally prefixed by g (regex), j (JSON) or f (f-string)
		char prefix = 0;
		size_t bt = i;
		if ((c == 'g' || c == 'j' || c == 'f') && i + 1 < n && q[i + 1] == '`') { prefix = (char)c; bt = i + 1; }
		if (q[bt] == '`') {
			size_t e = bt + 1;
			bool esc = false;
			while (e < n) {
				char ch = q[e];
				if (ch == '\r' || ch == '\n') fail("Unterminated string at position " + std::to_string(bt));
				if (esc) esc = false;
				else if (ch == '\\') esc = true;
				else if (ch == '`') break;
				++e;
			}
			if (e >= n) fail("Unterminated string at position " + std::to_string(bt));
			std::string raw = q.substr(bt + 1, e - bt - 1);
			i = e + 1;
			if (prefix == 'f') {
				t.k = TK::FStr;
				t.s = raw;
				t.pos = bt + 1;
				toks.push_back(t);
				continue;
			}
			t.k = TK::Node;
			if (prefix == 'j') {
				// JSON literals keep their JSON escapes; only \\ and \` are unescaped
				std::string text;
				for (size_t k = 0; k < raw.size(); ++k) {
					if (raw[k] == '\\' && k + 1 < raw.size() && (raw[k + 1] == '`' || raw[k + 1] == '\\')) { text += raw[k + 1]; ++k; }
					else text += raw[k];
				}
				ParserOptions po;
				po.loggerLevel = Severity::JSON5;
				ParseResult pr = parseJson(text, po);
				if (pr.fatal) fail("Invalid JSON literal j`" + text + "`" + (pr.lint.empty() ? "" : ": " + pr.lint.back().message));
				t.node = pr.json;
			}
			else if (prefix == 'g') t.node = mkRegex(unescapeBacktick(raw));
			else t.node = mkStr(unescapeBacktick(raw));
			toks.push_back(t);
			continue;
		}
		if (isUqsStart(c) || isUEscape(q, i)) {
			// unquoted string; \uXXXX escapes are allowed (and decoded), as in upstream
			std::string w;
			size_t e = i;
			while (e < n) {
				if (isUEscape(q, e)) {
					unsigned cp = (unsigned)strtoul(q.substr(e + 2, 4).c_str(), nullptr, 16);
					e += 6;
					if (cp >= 0xD800 && cp < 0xDC00 && isUEscape(q, e)) {
						unsigned lo = (unsigned)strtoul(q.substr(e + 2, 4).c_str(), nullptr, 16);
						if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); e += 6; }
					}
					char buf[8];
					w.append(buf, (size_t)g_unichar_to_utf8((gunichar)cp, buf));
				}
				else if (isUqsChar((unsigned char)q[e])) w += q[e++];
				else break;
			}
			i = e;
			if (w == "null") { t.k = TK::Node; t.node = mkNull(); }
			else if (w == "true" || w == "false") { t.k = TK::Node; t.node = mkBool(w == "true"); }
			else if (w == "NaN") { t.k = TK::Node; t.node = mkFloat(NAN); }
			else if (w == "Infinity") { t.k = TK::Node; t.node = mkFloat(INFINITY); }
			else if (w == "not") { t.k = TK::Binop; t.s = "not"; }
			else { t.k = TK::Uqs; t.s = w; }
			toks.push_back(t);
			continue;
		}
		fail("Invalid token \"" + std::string(1, (char)c) + "\" at position " + std::to_string(i));
	}
	if (toks.empty()) fail("Empty query");
	// brace matching
	std::vector<char> stack;
	for (auto& t : toks) {
		if (t.k != TK::Delim) continue;
		if (t.d == '(' || t.d == '[' || t.d == '{') stack.push_back(t.d);
		else if (t.d == ')' || t.d == ']' || t.d == '}') {
			char open = t.d == ')' ? '(' : t.d == ']' ? '[' : '{';
			if (stack.empty() || stack.back() != open) fail(std::string("Unmatched '") + t.d + "' at position " + std::to_string(t.pos));
			stack.pop_back();
		}
	}
	if (!stack.empty()) fail(std::string("Unclosed '") + stack.back() + "'");
	Tok end;
	end.k = TK::End;
	end.pos = q.size();
	toks.push_back(end);
	return toks;
}

int binopPrec(const std::string& op)
{
	if (op == "&" || op == "|" || op == "^") return 0;
	if (op == "=~" || op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=") return 1;
	if (op == "+" || op == "-") return 2;
	if (op == "//" || op == "%" || op == "*" || op == "/") return 3;
	if (op == "**") return 5;
	return -100;
}

EP mk(EK k)
{
	auto e = std::make_shared<Expr>();
	e->kind = k;
	return e;
}

// ================================================================ parser
struct Parser {
	std::vector<Tok> t;
	size_t p = 0;
	std::set<std::string>* declared;

	const Tok& cur() const { return t[p]; }
	bool isDelim(char d, size_t at) const { return at < t.size() && t[at].k == TK::Delim && t[at].d == d; }
	bool isDelim(char d) const { return isDelim(d, p); }
	void expect(char d)
	{
		if (!isDelim(d)) fail(std::string("Expected '") + d + "' at position " + std::to_string(cur().pos));
		++p;
	}
	bool atExprEnd() const
	{
		const Tok& k = cur();
		return k.k == TK::End || (k.k == TK::Delim && strchr(",]):};=", k.d));
	}

	static int unopPrec(const std::string& op) { return op == "not" ? -2 : 4; }

	static EP wrapUnop(const std::string& op, EP x)
	{
		EP u = mk(EK::Unop);
		u->name = op;
		u->a = std::move(x);
		return u;
	}

	// upstream's UnaryOp.AddToStack: adjacent "- -" and "+ +" cancel; "not not" does not
	static void pushUnop(std::vector<std::string>& st, const std::string& op)
	{
		if (!st.empty() && st.back() == op && op != "not") st.pop_back();
		else st.push_back(op);
	}

	// an expression up to the next ',', ']', ')', ':', '}', ';', '=' or the end.
	// Binary operators use precedence climbing (shunting yard). Unary operators work like
	// upstream's: they are stacked, and when a binary operator follows their operand, each one
	// (innermost first) applies to the operand if it binds tighter than that operator, and
	// otherwise to that operator's result.
	EP parseExprFunc(int = 0)
	{
		struct Op { std::string name; int prec; bool rightAssoc; std::vector<std::string> wraps; };
		std::vector<EP> operands;
		std::vector<Op> ops;
		std::vector<std::string> unops;
		bool haveOperand = false;
		auto reduce = [&]() {
			Op op = ops.back();
			ops.pop_back();
			EP r = operands.back(); operands.pop_back();
			EP l = operands.back(); operands.pop_back();
			EP b = mk(EK::Binop);
			b->name = op.name;
			b->a = l;
			b->b = r;
			for (auto& u : op.wraps) b = wrapUnop(u, b);
			operands.push_back(b);
		};
		while (!atExprEnd()) {
			const Tok& k = cur();
			if (k.k == TK::Binop) {
				if (!haveOperand) {
					if (k.s != "-" && k.s != "+" && k.s != "not") fail("Binop " + k.s + " with invalid left operand");
					pushUnop(unops, k.s);
					++p;
					continue;
				}
				if (k.s == "not") fail("'not' is a unary operator and cannot follow an expression");
				Op op{ k.s, binopPrec(k.s), k.s == "**", {} };
				while (!unops.empty()) {
					std::string u = unops.back();
					unops.pop_back();
					int up = unopPrec(u);
					bool binopWins = up < op.prec || (up == op.prec && op.rightAssoc);
					if (binopWins) op.wraps.push_back(u);
					else operands.back() = wrapUnop(u, operands.back());
				}
				while (!ops.empty() && (ops.back().prec > op.prec || (ops.back().prec == op.prec && !op.rightAssoc))) reduce();
				ops.push_back(op);
				haveOperand = false;
				++p;
				continue;
			}
			if (haveOperand) fail("Two expressions with no binary operator in between (position " + std::to_string(k.pos) + ")");
			EP x = parseExpr(true);
			if (atExprEnd()) {
				// nothing left for the unary operators to compete with
				while (!unops.empty()) { x = wrapUnop(unops.back(), x); unops.pop_back(); }
			}
			operands.push_back(x);
			haveOperand = true;
		}
		if (!haveOperand) {
			if (operands.empty() && ops.empty() && unops.empty()) fail("No expression found where scalar expected (position " + std::to_string(cur().pos) + ")");
			fail("Expression ends with an operator (position " + std::to_string(cur().pos) + ")");
		}
		while (!ops.empty()) reduce();
		return operands.back();
	}

	// a primary expression followed by any indexers (stopAtArrow: for the right side of "->")
	EP parseExpr(bool allowArrow)
	{
		EP base;
		const Tok& k = cur();
		switch (k.k) {
			case TK::Node: base = mk(EK::Lit); base->lit = k.node; ++p; break;
			case TK::Cur: base = mk(EK::Cur); ++p; break;
			case TK::FStr: base = parseFString(k); ++p; break;
			case TK::Uqs:
				if (isDelim('(', p + 1)) {
					const FuncDef* fd = findFunction(k.s);
					if (!fd) fail("'" + k.s + "' is not the name of a RemesPath function.");
					p += 2;
					base = parseArgs(fd);
				}
				else if (declared && declared->count(k.s)) { base = mk(EK::Var); base->name = k.s; ++p; }
				else { base = mk(EK::Lit); base->lit = mkStr(k.s); ++p; }
				break;
			case TK::Delim:
				if (k.d == '(') {
					++p;
					base = parseExprFunc(-100);
					expect(')');
					break;
				}
				fail(std::string("Invalid token '") + k.d + "' at position " + std::to_string(k.pos));
			case TK::Arrow:
				fail("'->' without a preceding expression");
			default:
				fail("Unexpected end of query");
		}
		std::vector<Indexer> idx;
		while (true) {
			Indexer ix;
			if (isDelim('.')) {
				++p;
				if (isDelim('.')) {
					++p;
					ix.recursive = true;
					if (isDelim('[')) { ++p; parseList(ix); idx.push_back(ix); continue; }
				}
				if (cur().k == TK::Binop && cur().s == "*") {
					++p;
					ix.kind = ix.recursive ? Indexer::RecStar : Indexer::Star;
					idx.push_back(ix);
					continue;
				}
				ix.fromDot = true;
				ix.items.push_back(parseDotKey());
				idx.push_back(ix);
				continue;
			}
			if (isDelim('!') && (isDelim('.', p + 1) || isDelim('[', p + 1))) {
				p += 2;
				ix.negated = true;
				if (t[p - 1].d == '.') {
					if (isDelim('.')) fail("Recursive negated indexers (of the form \"!..a\" or \"!..[g`a`]\") are not currently supported.");
					ix.fromDot = true;
					ix.items.push_back(parseDotKey());
				}
				else parseList(ix);
				idx.push_back(ix);
				continue;
			}
			if (isDelim('[')) {
				++p;
				if (cur().k == TK::Binop && cur().s == "*" && isDelim(']', p + 1)) {
					p += 2;
					ix.kind = Indexer::Star;
					idx.push_back(ix);
					continue;
				}
				parseList(ix);
				idx.push_back(ix);
				continue;
			}
			if (isDelim('{')) {
				++p;
				parseProjection(ix);
				idx.push_back(ix);
				continue;
			}
			if (allowArrow && cur().k == TK::Arrow) {
				++p;
				ix.kind = Indexer::Map;
				ix.expr = parseMapRhs();
				idx.push_back(ix);
				continue;
			}
			break;
		}
		if (idx.empty()) return base;
		EP e = mk(EK::Indexed);
		e->a = base;
		e->idx = std::move(idx);
		return e;
	}

	EP parseMapRhs()
	{
		// an expression without its own "->" (chained maps continue the outer chain), with
		// optional leading unary operators
		std::vector<std::string> unops;
		while (cur().k == TK::Binop && (cur().s == "-" || cur().s == "+" || cur().s == "not")) { pushUnop(unops, cur().s); ++p; }
		EP x = parseExpr(false);
		while (!unops.empty()) { x = wrapUnop(unops.back(), x); unops.pop_back(); }
		return x;
	}

	EP parseDotKey()
	{
		const Tok& k = cur();
		EP e = mk(EK::Lit);
		if (k.k == TK::Uqs) e->lit = mkStr(k.s);
		else if (k.k == TK::Node && (k.node->type == STR || k.node->type == REGEX)) e->lit = k.node;
		else fail("'.' syntax for indexers requires that the indexer be a string, regex, or '*'");
		++p;
		return e;
	}

	EP parseSlicerOrExpr()
	{
		// [a][:b][:c] where a, b, c are integer expressions
		EP first;
		if (!isDelim(':')) {
			first = parseExprFunc(-100);
			if (!isDelim(':')) return first;
		}
		EP sl = mk(EK::Slice);
		sl->args.push_back(first);
		int parts = 1;
		while (isDelim(':') && parts < 3) {
			++p;
			++parts;
			if (isDelim(':') || isDelim(',') || isDelim(']') || isDelim(')')) sl->args.push_back(nullptr);
			else sl->args.push_back(parseExprFunc(-100));
		}
		return sl;
	}

	void parseList(Indexer& ix)
	{
		ix.kind = Indexer::List;
		if (isDelim(']')) fail("Empty indexer");
		while (true) {
			if (isDelim(',')) fail("Comma before first token in indexer");
			ix.items.push_back(parseSlicerOrExpr());
			if (isDelim(']')) { ++p; return; }
			if (isDelim(',')) { ++p; continue; }
			fail("Consecutive indexers must be separated by commas (position " + std::to_string(cur().pos) + ")");
		}
	}

	void parseProjection(Indexer& ix)
	{
		bool isObj = false;
		bool first = true;
		while (!isDelim('}')) {
			bool keyed = (cur().k == TK::Uqs || (cur().k == TK::Node && cur().node->type == STR)) && isDelim(':', p + 1);
			if (first) isObj = keyed;
			else if (keyed != isObj) fail("Projection mixes key-value pairs and plain values");
			first = false;
			if (keyed) {
				ix.keys.push_back(cur().k == TK::Uqs ? cur().s : cur().node->s);
				p += 2;
			}
			ix.items.push_back(parseExprFunc(-100));
			if (isDelim(',')) { ++p; continue; }
			if (!isDelim('}')) fail("Expected ',' or '}' in projection at position " + std::to_string(cur().pos));
		}
		++p;
		ix.kind = isObj ? Indexer::ObjProj : Indexer::ArrProj;
	}

	EP parseArgs(const FuncDef* fd)
	{
		EP f = mk(EK::Func);
		f->fn = fd;
		if (isDelim(')')) { ++p; }
		else {
			while (true) {
				if (isDelim(',')) { f->args.push_back(nullptr); ++p; continue; }
				if (isDelim(')')) { f->args.push_back(nullptr); ++p; break; }
				bool spread = false;
				if (cur().k == TK::Binop && cur().s == "*") { spread = true; ++p; }
				f->args.push_back(parseSlicerOrExpr());   // slicers are allowed as arguments (s_slice)
				if (spread) {
					if (!isDelim(')')) fail("Only the final argument to a function can be spread");
					f->spreadLast = true;
				}
				if (isDelim(',')) { ++p; if (isDelim(')')) { ++p; break; } continue; }
				if (isDelim(')')) { ++p; break; }
				fail("Expected ',' or ')' in arguments of " + fd->name + " at position " + std::to_string(cur().pos));
			}
		}
		// trailing omitted optional arguments are just absent
		while (!f->args.empty() && !f->args.back()) f->args.pop_back();
		int n = (int)f->args.size();
		if (!f->spreadLast) {
			if (n < fd->minArgs) fail(fd->name + " requires at least " + std::to_string(fd->minArgs) + " arguments, got " + std::to_string(n));
			if (fd->maxArgs >= 0 && n > fd->maxArgs) fail(fd->name + " takes at most " + std::to_string(fd->maxArgs) + " arguments, got " + std::to_string(n));
		}
		return f;
	}

	EP parseFString(const Tok& k)
	{
		EP f = mk(EK::FStr);
		const std::string& s = k.s;
		std::string lit;
		size_t i = 0;
		while (i < s.size()) {
			char c = s[i];
			if (c == '{' && i + 1 < s.size() && s[i + 1] == '{') { lit += '{'; i += 2; continue; }
			if (c == '}' && i + 1 < s.size() && s[i + 1] == '}') { lit += '}'; i += 2; continue; }
			if (c == '}') fail("Unmatched '}' in f-string");
			if (c == '{') {
				size_t e = s.find('}', i + 1);
				if (e == std::string::npos) fail("Unclosed '{' in f-string");
				Parser sub;
				sub.t = tokenize(s.substr(i + 1, e - i - 1));
				sub.declared = declared;
				f->fstrLits.push_back(unescapeBacktick(lit));
				lit.clear();
				f->args.push_back(sub.parseExprFunc(-100));
				if (sub.cur().k != TK::End) fail("Invalid expression inside f-string");
				i = e + 1;
				continue;
			}
			lit += c;
			++i;
		}
		f->fstrLits.push_back(unescapeBacktick(lit));
		return f;
	}
};

}  // namespace

// ================================================================ evaluation helpers
int64_t toInt(const JNode& n, const char* what)
{
	if (n.type == INT) return n.i;
	if (n.type == BOOL) return n.b ? 1 : 0;
	fail(std::string(what) + " must be an integer, got " + dtypeName(n.type));
}

double toNum(const JNode& n, const char* what)
{
	if (n.type == INT || n.type == FLOAT || n.type == BOOL) return n.asDouble();
	fail(std::string(what) + " must be a number, got " + dtypeName(n.type));
}

const std::string& toStr(const JNode& n, const char* what)
{
	if (n.type != STR) fail(std::string(what) + " must be a string, got " + dtypeName(n.type));
	return n.s;
}

std::shared_ptr<Regex> toRegex(const JNode& n, bool stringIsLiteral)
{
	if (n.type == REGEX) return n.regex;
	if (n.type == STR) {
		if (!stringIsLiteral) return std::make_shared<Regex>(n.s);
		gchar* esc = g_regex_escape_string(n.s.c_str(), (gint)n.s.size());
		auto r = std::make_shared<Regex>(esc);
		g_free(esc);
		return r;
	}
	fail("Expected a regex or string, got " + dtypeName(n.type));
}

std::vector<size_t> sliceIndices(const JNode& sl, size_t len)
{
	// Python slice semantics
	long L = (long)len;
	long step = sl.slHas[2] ? sl.sl[2] : 1;
	if (step == 0) fail("Slice step cannot be zero");
	long start, stop;
	if (step > 0) {
		start = sl.slHas[0] ? sl.sl[0] : 0;
		stop = sl.slHas[1] ? sl.sl[1] : L;
		if (start < 0) start = std::max(0L, start + L);
		if (stop < 0) stop = std::max(0L, stop + L);
		start = std::min(start, L);
		stop = std::min(stop, L);
	}
	else {
		start = sl.slHas[0] ? sl.sl[0] : L - 1;
		stop = sl.slHas[1] ? sl.sl[1] : -L - 1;
		if (start < 0) start += L;
		if (stop < 0) stop += L;
		start = std::min(start, L - 1);
		if (stop < -1) stop = -1;
	}
	std::vector<size_t> out;
	if (step > 0) for (long k = start; k < stop; k += step) out.push_back((size_t)k);
	else for (long k = start; k > stop; k += step) if (k >= 0) out.push_back((size_t)k);
	return out;
}

std::string compactRepr(const JNode& n)
{
	return n.type == STR ? n.s : toString(n, true, ": ", ", ");
}

size_t utf16Len(const std::string& s)
{
	size_t n = 0;
	for (const char* p = s.c_str(); *p; p = g_utf8_next_char(p)) n += g_utf8_get_char(p) > 0xFFFF ? 2 : 1;
	return n;
}

JP Arg::call(const JP& cur) const
{
	if (!fn) return v;
	return evalExpr(*fn, cur, *ctx);
}

bool dependsOnInput(const Expr& e)
{
	switch (e.kind) {
		case EK::Cur: return true;
		case EK::Lit: case EK::Var: return false;
		case EK::Unop: return dependsOnInput(*e.a);
		case EK::Binop: return dependsOnInput(*e.a) || dependsOnInput(*e.b);
		case EK::Indexed: return dependsOnInput(*e.a);
		case EK::Func: case EK::FStr: case EK::Slice:
			for (auto& a : e.args) if (a && dependsOnInput(*a)) return true;
			return false;
	}
	return false;
}

namespace {

// ---------------------------------------------------------------- binary operators
JP scalarBinop(const std::string& op, const JNode& a, const JNode& b)
{
	auto bothIn = [&](uint32_t mask) { return (a.type & mask) && (b.type & mask); };
	const uint32_t INTB = INT | BOOL, NUMB = INT | FLOAT | BOOL;
	auto ival = [](const JNode& x) { return x.type == BOOL ? (int64_t)x.b : x.i; };
	auto typeErr = [&](const char* what) -> JP {
		fail(std::string("Can't ") + what + " objects of types " + dtypeName(a.type) + " and " + dtypeName(b.type));
	};
	if (op == "+") {
		if (bothIn(INTB)) return mkInt(ival(a) + ival(b));
		if (bothIn(NUMB)) return mkFloat(a.asDouble() + b.asDouble());
		if (a.type == STR && b.type == STR) return mkStr(a.s + b.s);
		return typeErr("add");
	}
	if (op == "-") {
		if (bothIn(INTB)) return mkInt(ival(a) - ival(b));
		if (bothIn(NUMB)) return mkFloat(a.asDouble() - b.asDouble());
		return typeErr("subtract");
	}
	if (op == "*") {
		if (bothIn(INTB)) return mkInt(ival(a) * ival(b));
		if (bothIn(NUMB)) return mkFloat(a.asDouble() * b.asDouble());
		if (a.type == STR && (b.type & INTB)) {
			std::string r;
			for (int64_t k = 0; k < ival(b); ++k) r += a.s;
			return mkStr(r);
		}
		return typeErr("multiply");
	}
	if (op == "/") {
		if (bothIn(NUMB)) return mkFloat(a.asDouble() / b.asDouble());
		return typeErr("divide");
	}
	if (op == "//") {
		if (bothIn(NUMB)) return mkInt((int64_t)std::floor(a.asDouble() / b.asDouble()));
		return typeErr("floor divide");
	}
	if (op == "%") {
		if (bothIn(INTB)) {
			if (ival(b) == 0) fail("Attempted to divide by zero");
			return mkInt(ival(a) % ival(b));
		}
		if (bothIn(NUMB)) return mkFloat(std::fmod(a.asDouble(), b.asDouble()));
		return typeErr("use modulo operator on");
	}
	if (op == "**") {
		if (bothIn(NUMB)) return mkFloat(std::pow(a.asDouble(), b.asDouble()));
		return typeErr("exponentiate");
	}
	if (op == "&" || op == "|" || op == "^") {
		if (a.type == BOOL && b.type == BOOL)
			return mkBool(op == "&" ? (a.b && b.b) : op == "|" ? (a.b || b.b) : (a.b != b.b));
		if (bothIn(INTB)) {
			int64_t x = ival(a), y = ival(b);
			return mkInt(op == "&" ? (x & y) : op == "|" ? (x | y) : (x ^ y));
		}
		return typeErr(op == "&" ? "bitwise AND" : op == "|" ? "bitwise OR" : "bitwise XOR");
	}
	if (op == "=~") {
		if (a.type != STR) fail("=~ requires a string on the left, got " + dtypeName(a.type));
		size_t ms = 0, me = 0;
		return mkBool(toRegex(b, false)->search(a.s, ms, me));
	}
	if (op == "==" || op == "!=") {
		bool eq;
		try { eq = equals(a, b); }
		catch (const std::invalid_argument&) { eq = false; }
		return mkBool(op == "==" ? eq : !eq);
	}
	int c;
	try { c = compare(a, b); }
	catch (const std::invalid_argument& ex) { fail(ex.what()); }
	if (op == "<") return mkBool(c < 0);
	if (op == ">") return mkBool(c > 0);
	if (op == "<=") return mkBool(c <= 0);
	return mkBool(c >= 0);
}

JP binop(const std::string& op, const JP& a, const JP& b)
{
	bool ai = a->isIterable(), bi = b->isIterable();
	if (!ai && !bi) return scalarBinop(op, *a, *b);
	if (ai && !bi) {
		if (a->type == ARR) {
			JP r = mkArr(a->position);
			for (auto& x : a->arr) r->arr.push_back(binop(op, x, b));
			return r;
		}
		JP r = mkObj(a->position);
		for (auto& kv : a->obj.items) r->obj.set(kv.first, binop(op, kv.second, b));
		return r;
	}
	if (!ai && bi) {
		if (b->type == ARR) {
			JP r = mkArr(b->position);
			for (auto& x : b->arr) r->arr.push_back(binop(op, a, x));
			return r;
		}
		JP r = mkObj(b->position);
		for (auto& kv : b->obj.items) r->obj.set(kv.first, binop(op, a, kv.second));
		return r;
	}
	if (a->type != b->type) fail("Can't have a binop between an array and an object");
	if (a->type == ARR) {
		if (a->arr.size() != b->arr.size())
			fail("Tried to apply a binop to two arrays of unequal length (" + std::to_string(a->arr.size()) + " and " + std::to_string(b->arr.size()) + ")");
		JP r = mkArr(a->position);
		for (size_t k = 0; k < a->arr.size(); ++k) r->arr.push_back(binop(op, a->arr[k], b->arr[k]));
		return r;
	}
	if (a->obj.size() != b->obj.size()) fail("Tried to apply a binop to two objects with different numbers of keys");
	JP r = mkObj(a->position);
	for (auto& kv : a->obj.items) {
		JP bv = b->obj.get(kv.first);
		if (!bv) fail("Tried to apply a binop to two objects with different keys");
		r->obj.set(kv.first, binop(op, kv.second, bv));
	}
	return r;
}

JP scalarUnop(const std::string& op, const JP& x);

// unary operators are vectorized one level deep (like vectorized functions)
JP unop(const std::string& op, const JP& x)
{
	if (x->type == ARR) {
		JP r = mkArr(x->position);
		for (auto& v : x->arr) r->arr.push_back(scalarUnop(op, v));
		return r;
	}
	if (x->type == OBJ) {
		JP r = mkObj(x->position);
		for (auto& kv : x->obj.items) r->obj.set(kv.first, scalarUnop(op, kv.second));
		return r;
	}
	return scalarUnop(op, x);
}

JP scalarUnop(const std::string& op, const JP& x)
{
	if (op == "not") return mkBool(!truthy(*x));
	if (op == "-") {
		if (x->type == INT) return mkInt(-x->i);
		if (x->type == FLOAT) return mkFloat(-x->d);
		if (x->type == BOOL) return mkInt(x->b ? -1 : 0);
		fail("Unary minus can only be applied to numbers, got " + dtypeName(x->type));
	}
	// unary plus
	if (x->type == BOOL) return mkInt(x->b ? 1 : 0);
	if (x->type == INT) return mkInt(x->i);
	if (x->type == FLOAT) return mkFloat(x->d);
	fail("Unary plus can only be applied to numbers, got " + dtypeName(x->type));
}

// ---------------------------------------------------------------- indexers
struct Item {
	bool keyed = false;
	std::string key;
	JP node;
};

struct IdxOut {
	std::vector<Item> items;
	bool hasOneOption = false;
	bool isDict = false;
	bool isProjection = false;
};

void recursiveKeySearch(const JP& x, const std::vector<JP>& keys, std::vector<Item>& out)
{
	// like upstream's recursive varname list: yield values of matching keys, descend into the others
	if (x->type == ARR) {
		for (auto& v : x->arr) recursiveKeySearch(v, keys, out);
	}
	else if (x->type == OBJ) {
		for (auto& k : keys) {
			for (auto& kv : x->obj.items) {
				bool match = k->type == STR ? kv.first == k->s : k->regex->isMatch(kv.first);
				if (match) out.push_back({false, "", kv.second});
				else recursiveKeySearch(kv.second, {k}, out);
			}
		}
	}
}

void flattenScalars(const JP& x, std::vector<Item>& out, int depth = 0)
{
	if (depth > 512) fail("Max recursion depth (512) reached while recursively flattening iterable.");
	if (x->type == ARR) { for (auto& v : x->arr) { if (v->isIterable()) flattenScalars(v, out, depth + 1); else out.push_back({false, "", v}); } }
	else if (x->type == OBJ) { for (auto& kv : x->obj.items) { if (kv.second->isIterable()) flattenScalars(kv.second, out, depth + 1); else out.push_back({false, "", kv.second}); } }
}

JP evalSliceExpr(const Expr& e, const JP& cur, Ctx& ctx)
{
	JP sl = std::make_shared<JNode>();
	sl->type = SLICE;
	sl->nslice = (int)e.args.size();
	for (int k = 0; k < (int)e.args.size() && k < 3; ++k) {
		if (!e.args[(size_t)k]) continue;
		JP v = evalExpr(*e.args[(size_t)k], cur, ctx);
		if (v->type == NUL) continue;
		if (v->type != INT) fail("Found non-integer while parsing a slicer");
		sl->sl[k] = (int)v->i;
		sl->slHas[k] = true;
	}
	return sl;
}

IdxOut applyIndexer(const Indexer& ix, const JP& x, Ctx& ctx)
{
	IdxOut r;
	switch (ix.kind) {
		case Indexer::Star:
			if (x->type == OBJ) { for (auto& kv : x->obj.items) r.items.push_back({true, kv.first, kv.second}); }
			else if (x->type == ARR) { for (auto& v : x->arr) r.items.push_back({false, "", v}); }
			else fail("Cannot apply '*' indexer to a " + dtypeName(x->type));
			return r;
		case Indexer::RecStar:
			flattenScalars(x, r.items);
			return r;
		case Indexer::ObjProj:
			r.isProjection = true;
			for (size_t k = 0; k < ix.items.size(); ++k) r.items.push_back({true, ix.keys[k], evalExpr(*ix.items[k], x, ctx)});
			return r;
		case Indexer::ArrProj:
			r.isProjection = true;
			for (auto& e : ix.items) r.items.push_back({false, "", evalExpr(*e, x, ctx)});
			return r;
		case Indexer::Map:
			r.isProjection = true;
			r.hasOneOption = true;
			r.items.push_back({false, "", evalExpr(*ix.expr, x, ctx)});
			return r;
		case Indexer::List:
			break;
	}
	// a list: keys/regexes, indices/slices, or a boolean index
	std::vector<JP> vals;
	for (auto& e : ix.items) vals.push_back(e->kind == EK::Slice ? evalSliceExpr(*e, x, ctx) : evalExpr(*e, x, ctx));
	uint32_t types = 0;
	for (auto& v : vals) types |= v->type;
	bool isKeys = (types & ~(uint32_t)(STR | REGEX)) == 0;
	bool isInds = (types & ~(uint32_t)(INT | SLICE)) == 0;
	if (!isKeys && !isInds) {
		if (vals.size() != 1 || ix.fromDot) {
			if (vals.size() > 1) fail("Cannot have indexers with a mix of ints/slicers and strings/regexes");
			fail("'.' syntax for indexers requires that the indexer be a string, regex, or '*'");
		}
		if (ix.negated) fail("Negated boolean indices are not supported; just invert the logic to get the same effect.");
		if (ix.recursive) fail("Recursive search for array indices and slices is not implemented");
		// boolean index
		const JP& inds = vals[0];
		r.isDict = x->type == OBJ;
		if (inds->type == BOOL) {
			if (inds->b) {
				if (x->type == ARR) for (auto& v : x->arr) r.items.push_back({false, "", v});
				else { r.hasOneOption = true; r.items.push_back({false, "", x}); }
			}
			return r;
		}
		if (inds->type == OBJ) {
			if (x->type != OBJ) fail("bool index is an object but the indexed value is not an object");
			if (inds->obj.size() != x->obj.size())
				fail("bool index length " + std::to_string(inds->obj.size()) + " does not match object/array length " + std::to_string(x->obj.size()) + ".");
			for (auto& kv : x->obj.items) {
				JP iv = inds->obj.get(kv.first);
				if (!iv) continue;
				if (iv->type != BOOL) fail("bool index contains non-booleans");
				if (iv->b) r.items.push_back({true, kv.first, kv.second});
			}
			return r;
		}
		if (inds->type == ARR) {
			if (x->type != ARR) fail("bool index is an array but the indexed value is not an array");
			if (inds->arr.size() != x->arr.size())
				fail("bool index length " + std::to_string(inds->arr.size()) + " does not match object/array length " + std::to_string(x->arr.size()) + ".");
			for (size_t k = 0; k < x->arr.size(); ++k) {
				if (inds->arr[k]->type != BOOL) fail("bool index contains non-booleans");
				if (inds->arr[k]->b) r.items.push_back({false, "", x->arr[k]});
			}
			return r;
		}
		return r;
	}
	if (isKeys && vals.size() > 0 && (types & (STR | REGEX))) {
		if (ix.recursive) {
			recursiveKeySearch(x, vals, r.items);
			return r;
		}
		r.isDict = true;
		r.hasOneOption = !ix.negated && vals.size() == 1 && vals[0]->type == STR;
		if (x->type != OBJ) fail("Cannot index a " + dtypeName(x->type) + " with a key; only objects have keys");
		if (ix.negated) {
			for (auto& kv : x->obj.items) {
				bool match = false;
				for (auto& v : vals) if (v->type == STR ? kv.first == v->s : v->regex->isMatch(kv.first)) { match = true; break; }
				if (!match) r.items.push_back({true, kv.first, kv.second});
			}
			return r;
		}
		for (auto& v : vals) {
			if (v->type == STR) {
				JP c = x->obj.get(v->s);
				if (c) r.items.push_back({true, v->s, c});
			}
			else for (auto& kv : x->obj.items) if (v->regex->isMatch(kv.first)) r.items.push_back({true, kv.first, kv.second});
		}
		return r;
	}
	// indices and slices
	if (ix.recursive) fail("Recursive search for array indices and slices is not implemented");
	if (x->type != ARR) fail("Cannot index a " + dtypeName(x->type) + " with an integer or slice; only arrays have indices");
	size_t len = x->arr.size();
	r.hasOneOption = !ix.negated && vals.size() == 1 && vals[0]->type == INT;
	if (ix.negated) {
		std::vector<bool> keep(len, true);
		for (auto& v : vals) {
			if (v->type == INT) { long k = (long)v->i; if (k < 0) k += (long)len; if (k >= 0 && k < (long)len) keep[(size_t)k] = false; }
			else for (size_t k : sliceIndices(*v, len)) keep[k] = false;
		}
		for (size_t k = 0; k < len; ++k) if (keep[k]) r.items.push_back({false, "", x->arr[k]});
		return r;
	}
	for (auto& v : vals) {
		if (v->type == INT) {
			long k = (long)v->i;
			if (k < 0) k += (long)len;
			if (k >= 0 && k < (long)len) r.items.push_back({false, "", x->arr[(size_t)k]});
		}
		else for (size_t k : sliceIndices(*v, len)) r.items.push_back({false, "", x->arr[k]});
	}
	return r;
}

bool emptyIterable(const JP& n) { return n->isIterable() && n->length() == 0; }

JP applyIndexers(const JP& obj, const std::vector<Indexer>& idxrs, size_t k, Ctx& ctx)
{
	IdxOut r = applyIndexer(idxrs[k], obj, ctx);
	bool last = k == idxrs.size() - 1;
	if (r.items.empty()) return r.isDict ? mkObj(obj->position) : mkArr(obj->position);
	bool keyed = r.items[0].keyed;
	if (last) {
		if (r.hasOneOption) return r.items[0].node;
		if (keyed) {
			JP o = mkObj(obj->position);
			for (auto& it : r.items) o->obj.set(it.key, it.node);
			return o;
		}
		JP a = mkArr(obj->position);
		for (auto& it : r.items) a->arr.push_back(it.node);
		return a;
	}
	if (r.isProjection) {
		if (keyed) {
			JP o = mkObj(0);
			for (auto& it : r.items) o->obj.set(it.key, it.node);
			return applyIndexers(o, idxrs, k + 1, ctx);
		}
		if (r.hasOneOption) return applyIndexers(r.items[0].node, idxrs, k + 1, ctx);
		JP a = mkArr(0);
		for (auto& it : r.items) a->arr.push_back(it.node);
		return applyIndexers(a, idxrs, k + 1, ctx);
	}
	if (r.hasOneOption) return applyIndexers(r.items[0].node, idxrs, k + 1, ctx);
	if (keyed) {
		JP o = mkObj(obj->position);
		for (auto& it : r.items) {
			JP sub = applyIndexers(it.node, idxrs, k + 1, ctx);
			if (!emptyIterable(sub)) o->obj.set(it.key, sub);
		}
		return o;
	}
	JP a = mkArr(obj->position);
	for (auto& it : r.items) {
		JP sub = applyIndexers(it.node, idxrs, k + 1, ctx);
		if (!emptyIterable(sub)) a->arr.push_back(sub);
	}
	return a;
}

// ---------------------------------------------------------------- function calls
JP callFunction(const Expr& e, const JP& cur, Ctx& ctx)
{
	const FuncDef& fd = *e.fn;
	std::vector<Arg> args;
	size_t nargs = e.args.size();
	for (size_t k = 0; k < nargs; ++k) {
		Arg a;
		a.ctx = &ctx;
		const EP& ex = e.args[k];
		unsigned bit = k < 31 ? (1u << k) : (1u << 31);
		if (!ex) a.v = mkNull();
		else if ((fd.lambdaArgs & bit) && dependsOnInput(*ex)) { a.fn = ex.get(); a.v = cur; }
		else a.v = evalExpr(*ex, cur, ctx);
		if (k == nargs - 1 && e.spreadLast && !a.fn) {
			if (a.v && a.v->type == ARR) {
				for (auto& x : a.v->arr) { Arg s; s.ctx = &ctx; s.v = x; args.push_back(s); }
				continue;
			}
		}
		args.push_back(a);
	}
	int n = (int)args.size();
	if (n < fd.minArgs) fail(fd.name + " requires at least " + std::to_string(fd.minArgs) + " arguments, got " + std::to_string(n));
	if (fd.maxArgs >= 0 && n > fd.maxArgs) fail(fd.name + " takes at most " + std::to_string(fd.maxArgs) + " arguments, got " + std::to_string(n));
	// omitted optional arguments are null (upstream's PadToMaxArgs)
	while (fd.maxArgs > 0 && (int)args.size() < fd.maxArgs) { Arg a; a.ctx = &ctx; a.v = mkNull(); args.push_back(a); }
	if (fd.vectorized && n > 0 && !args[0].fn && args[0].v->isIterable()) {
		JP x = args[0].v;
		if (x->type == ARR) {
			JP out = mkArr(x->position);
			for (auto& el : x->arr) {
				std::vector<Arg> a2 = args;
				a2[0].v = el;
				out->arr.push_back(fd.impl(a2, ctx));
			}
			return out;
		}
		JP out = mkObj(x->position);
		for (auto& kv : x->obj.items) {
			std::vector<Arg> a2 = args;
			a2[0].v = kv.second;
			out->obj.set(kv.first, fd.impl(a2, ctx));
		}
		return out;
	}
	return fd.impl(args, ctx);
}

}  // namespace

JP evalExpr(const Expr& e, const JP& cur, Ctx& ctx)
{
	switch (e.kind) {
		case EK::Lit:
			// a fresh node each time for scalars, so that mutating one copy does not change the others
			switch (e.lit->type) {
				case BOOL: return mkBool(e.lit->b);
				case INT: return mkInt(e.lit->i);
				case FLOAT: return mkFloat(e.lit->d);
				case STR: return mkStr(e.lit->s);
				case NUL: return mkNull();
				default: return e.lit;
			}
		case EK::Cur: return cur;
		case EK::Var: {
			auto it = ctx.vars.find(e.name);
			if (it == ctx.vars.end()) fail("Variable " + e.name + " referenced before it was defined");
			return it->second;
		}
		case EK::Unop: return unop(e.name, evalExpr(*e.a, cur, ctx));
		case EK::Binop: return binop(e.name, evalExpr(*e.a, cur, ctx), evalExpr(*e.b, cur, ctx));
		case EK::Func: return callFunction(e, cur, ctx);
		case EK::Slice: return evalSliceExpr(e, cur, ctx);
		case EK::FStr: {
			std::string s;
			for (size_t k = 0; k < e.args.size(); ++k) {
				s += e.fstrLits[k];
				s += compactRepr(*evalExpr(*e.args[k], cur, ctx));
			}
			s += e.fstrLits.back();
			return mkStr(s);
		}
		case EK::Indexed: {
			JP base = evalExpr(*e.a, cur, ctx);
			bool firstIsProj = e.idx[0].kind == Indexer::ObjProj || e.idx[0].kind == Indexer::ArrProj || e.idx[0].kind == Indexer::Map;
			if (!base->isIterable() && !firstIsProj) {
				if (e.idx[0].kind == Indexer::List && e.idx[0].items.size() == 1) {
					// boolean index on a scalar, e.g. @[@ > 2] on 3
					return applyIndexers(base, e.idx, 0, ctx);
				}
				fail("Cannot index a " + dtypeName(base->type) + " (only arrays and objects can be indexed)");
			}
			return applyIndexers(base, e.idx, 0, ctx);
		}
	}
	return mkNull();
}

}  // namespace rp

// ================================================================ statements
namespace {

using namespace rp;

struct Statement {
	enum Kind { Expr_, Var, For, EndFor, Assign } kind = Expr_;
	std::string name;
	EP lhs, rhs;   // Expr_: rhs; Var/For: rhs; Assign: lhs = rhs
};

std::vector<Statement> parseQuery(const std::string& q)
{
	std::vector<Tok> toks = tokenize(q);
	std::vector<Statement> stmts;
	std::set<std::string> declared;
	size_t p = 0;
	while (toks[p].k != TK::End) {
		// statement extent: up to a top-level ';'
		size_t e = p;
		int depth = 0;
		size_t eqAt = SIZE_MAX;
		while (toks[e].k != TK::End) {
			const Tok& tk = toks[e];
			if (tk.k == TK::Delim) {
				if (tk.d == '(' || tk.d == '[' || tk.d == '{') ++depth;
				else if (tk.d == ')' || tk.d == ']' || tk.d == '}') --depth;
				else if (tk.d == ';' && depth == 0) break;
				else if (tk.d == '=' && depth == 0 && eqAt == SIZE_MAX) eqAt = e;
			}
			++e;
		}
		if (e == p) { ++p; continue; }   // empty statement
		std::vector<Tok> st(toks.begin() + (long)p, toks.begin() + (long)e);
		Tok end;
		end.k = TK::End;
		end.pos = toks[e].pos;
		Statement s;
		auto parseRange = [&](size_t a, size_t b) -> EP {
			Parser pr;
			pr.t.assign(st.begin() + (long)a, st.begin() + (long)b);
			pr.t.push_back(end);
			pr.declared = &declared;
			EP ex = pr.parseExprFunc(-100);
			if (pr.cur().k != TK::End) fail("Unexpected token at position " + std::to_string(pr.cur().pos) + " (missing operator or ';'?)");
			return ex;
		};
		if (st.size() >= 2 && st[0].k == TK::Uqs && st[0].s == "end" && st[1].k == TK::Uqs && st[1].s == "for") {
			s.kind = Statement::EndFor;
		}
		else if (eqAt != SIZE_MAX && st[0].k == TK::Uqs && (st[0].s == "var" || st[0].s == "for") && eqAt == p + 2 && st[1].k == TK::Uqs) {
			s.kind = st[0].s == "var" ? Statement::Var : Statement::For;
			s.name = st[1].s;
			s.rhs = parseRange(3, st.size());
			declared.insert(s.name);
		}
		else if (eqAt != SIZE_MAX) {
			s.kind = Statement::Assign;
			s.lhs = parseRange(0, eqAt - p);
			s.rhs = parseRange(eqAt - p + 1, st.size());
		}
		else {
			s.kind = Statement::Expr_;
			s.rhs = parseRange(0, st.size());
		}
		stmts.push_back(s);
		p = e;
		if (toks[p].k == TK::Delim && toks[p].d == ';') ++p;
	}
	if (stmts.empty()) fail("Empty query");
	return stmts;
}

void mutateInto(JNode& target, const JNode& v)
{
	if (target.type == ARR) fail("Can't mutate an array.");
	if (target.type == OBJ) fail("Can't mutate an object.");
	if (v.isIterable()) fail("Can't convert a scalar to an array or object.");
	assignScalar(target, v);
}

JP runAssign(const Statement& s, Ctx& ctx)
{
	JP selected = evalExpr(*s.lhs, ctx.root, ctx);
	bool fn = dependsOnInput(*s.rhs);
	JP constVal = fn ? nullptr : evalExpr(*s.rhs, ctx.root, ctx);
	auto apply = [&](const JP& target) {
		JP v = fn ? evalExpr(*s.rhs, target, ctx) : constVal;
		mutateInto(*target, *v);
	};
	if (selected->type == OBJ) for (auto& kv : selected->obj.items) apply(kv.second);
	else if (selected->type == ARR) for (auto& x : selected->arr) apply(x);
	else apply(selected);
	return ctx.root;
}

// runs statements [from, to); returns the value of the last one
JP runStatements(const std::vector<Statement>& st, size_t from, size_t to, Ctx& ctx)
{
	JP last;
	for (size_t k = from; k < to; ++k) {
		const Statement& s = st[k];
		switch (s.kind) {
			case Statement::Expr_: last = evalExpr(*s.rhs, ctx.root, ctx); break;
			case Statement::Var: last = evalExpr(*s.rhs, ctx.root, ctx); ctx.vars[s.name] = last; break;
			case Statement::Assign: last = runAssign(s, ctx); break;
			case Statement::EndFor: break;
			case Statement::For: {
				JP arr = evalExpr(*s.rhs, ctx.root, ctx);
				if (arr->type != ARR) fail("Loop variable " + s.name + " must be an array, got " + dtypeName(arr->type));
				// loop body: up to the matching "end for" (or the end of the query)
				size_t end = k + 1;
				int nest = 0;
				for (; end < to; ++end) {
					if (st[end].kind == Statement::For) ++nest;
					else if (st[end].kind == Statement::EndFor) { if (nest == 0) break; --nest; }
				}
				for (auto& el : arr->arr) {
					ctx.vars[s.name] = el;
					runStatements(st, k + 1, end, ctx);
				}
				last = arr;
				k = end;   // skip the body and the "end for"
				if (k + 1 >= to) return last;
				break;
			}
		}
	}
	return last;
}

}  // namespace

JP remesSearch(const std::string& query, const JP& input)
{
	std::vector<Statement> st = parseQuery(query);
	rp::Ctx ctx;
	ctx.root = input;
	ctx.loopCounter = -1;
	JP r = runStatements(st, 0, st.size(), ctx);
	return r ? r : mkNull();
}

bool remesIsMutation(const std::string& query)
{
	try {
		for (auto& s : parseQuery(query)) if (s.kind == Statement::Assign) return true;
	}
	catch (const std::exception&) {}
	return false;
}

// ================================================================ paths
std::string formatKey(const std::string& key, int style)
{
	if (style == 1) return "[" + std::string("'") + [&] { std::string e; for (char c : key) { if (c == '\'' || c == '\\') e += '\\'; e += c; } return e; }() + "']";
	bool simple = !key.empty() && (isalpha((unsigned char)key[0]) || key[0] == '_');
	for (unsigned char c : key) if (!(isalnum(c) || c == '_')) simple = false;
	if (style == 2) {
		bool js = simple || (!key.empty() && key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_$") == std::string::npos && !isdigit((unsigned char)key[0]));
		return js ? "." + key : "[" + strToString(key, true) + "]";
	}
	if (simple) return "." + key;
	std::string e;
	for (char c : key) { if (c == '`' || c == '\\') e += '\\'; e += c; }
	return "[`" + e + "`]";
}

namespace {
bool findPath(const JP& node, const JNode* target, int style, std::string& path)
{
	if (node.get() == target) return true;
	if (node->type == ARR) {
		for (size_t k = 0; k < node->arr.size(); ++k) {
			std::string sub = "[" + std::to_string(k) + "]";
			if (findPath(node->arr[k], target, style, path)) { path = sub + path; return true; }
		}
	}
	else if (node->type == OBJ) {
		for (auto& kv : node->obj.items) {
			if (findPath(kv.second, target, style, path)) { path = formatKey(kv.first, style) + path; return true; }
		}
	}
	return false;
}
}

std::string pathTo(const JP& root, const JNode* target, int style)
{
	std::string path;
	if (!root || !findPath(root, target, style, path)) return "";
	return path;
}

}  // namespace jt
