// Runs RemesPath test cases extracted from upstream's RemesPathTests.cs (extract_cs_tests.py)
// against the C++ engine. Usage: rp_test cases.json [filter-substring]
#include "../linux/src/jnode.h"
#include "../linux/src/json_parser.h"
#include "../linux/src/remespath.h"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace jt;

static const char* FOO =
	"{\"foo\": [[0, 1, 2], [3.0, 4.0, 5.0], [6.0, 7.0, 8.0]], \"bar\": {\"a\": false, \"b\": [\"a`g\", \"bah\"]}, "
	"\"baz\": \"z\", \"quz\": {}, \"jub\": [], \"guzo\": [[[1]], [[2], [3]]], \"7\": [{\"foo\": 2}, 1], \"_\": {\"0\": 0}}";

static JP parse(const std::string& s)
{
	ParserOptions po;
	po.loggerLevel = Severity::FATAL;
	ParseResult pr = parseJson(s, po);
	return pr.json;
}

// upstream's pretty-printers use "\r\n"; the Linux port uses "\n"
static void normalizeEol(const JP& n)
{
	if (!n) return;
	if (n->type == STR) {
		std::string o;
		for (size_t i = 0; i < n->s.size(); ++i) {
			if (n->s[i] == '\r' && i + 1 < n->s.size() && n->s[i + 1] == '\n') continue;
			o += n->s[i];
		}
		n->s = o;
	}
	else if (n->type == ARR) for (auto& c : n->arr) normalizeEol(c);
	else if (n->type == OBJ) for (auto& kv : n->obj.items) normalizeEol(kv.second);
}

int main(int argc, char** argv)
{
	if (argc < 2) { fprintf(stderr, "usage: rp_test cases.json [filter]\n"); return 2; }
	std::ifstream f(argv[1]);
	std::stringstream ss;
	ss << f.rdbuf();
	JP cases = parse(ss.str());
	if (!cases || cases->type != ARR) { fprintf(stderr, "bad cases file\n"); return 2; }
	std::string filter = argc > 2 ? argv[2] : "";
	int pass = 0, failed = 0;
	for (auto& c : cases->arr) {
		const std::string& q = c->arr[0]->s;
		const std::string& expStr = c->arr[1]->s;
		if (!filter.empty() && q.find(filter) == std::string::npos) continue;
		JP input = parse(FOO);
		JP expected = parse(expStr);
		if (q.find("stringify") != std::string::npos || q.find("s_format") != std::string::npos) normalizeEol(expected);
		std::string got;
		bool ok = false;
		try {
			JP r = remesSearch(q, input);
			got = toString(*r);
			ok = expected && tryEquals(*r, *expected);
			// strings must match exactly (tryEquals is enough), types of numbers may differ (1 == 1.0)
		}
		catch (const std::exception& e) {
			got = std::string("EXCEPTION: ") + e.what();
		}
		if (ok) ++pass;
		else {
			++failed;
			printf("FAIL: %s\n  expected: %s\n  got:      %s\n", q.c_str(), expected ? toString(*expected).c_str() : ("(unparseable) " + expStr).c_str(), got.c_str());
		}
	}
	printf("\n%d passed, %d failed\n", pass, failed);
	return failed ? 1 : 0;
}
