// Runs other test cases extracted from upstream's tests (extract_cs_tests.py block: mode):
//   misc_test lint  cases.json   [input, desiredJson, [lint messages]]   (JsonParserTests, STRICT)
//   misc_test jsonl cases.json   [input, desiredJson]                    (JSON Lines)
//   misc_test tab   cases.json   [input, desiredRecords, keySep]         (JsonTabularizerTests)
//   misc_test csv   cases.json   [input, desiredCsv, delim, quote, header|null, boolsAsInts, eol]
#include "../linux/src/json_parser.h"
#include "../linux/src/tabularizer.h"
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace jt;

static JP parseLoose(const std::string& s)
{
	ParserOptions po;
	po.loggerLevel = Severity::FATAL;
	return parseJson(s, po).json;
}

static std::string show(const std::string& s)
{
	return strToString(s, true);
}

int main(int argc, char** argv)
{
	if (argc < 3) { fprintf(stderr, "usage: misc_test lint|jsonl|tab|csv cases.json\n"); return 2; }
	std::string mode = argv[1];
	std::ifstream f(argv[2]);
	std::stringstream ss;
	ss << f.rdbuf();
	JP cases = parseLoose(ss.str());
	int pass = 0, failed = 0, n = 0;
	for (auto& c : cases->arr) {
		++n;
		const std::string& inp = c->arr[0]->s;
		if (mode == "lint") {
			ParserOptions po;
			po.loggerLevel = Severity::STRICT;
			ParseResult pr = parseJson(inp, po);
			JP desired = parseLoose(c->arr[1]->s);
			std::string want, got;
			for (auto& l : c->arr[2]->arr) want += show(l->s) + "\n";
			for (auto& l : pr.lint) got += show(l.message) + "\n";
			bool ok = want == got && desired && pr.json && tryEquals(*desired, *pr.json);
			if (ok) { ++pass; continue; }
			++failed;
			printf("FAIL %d: %s\n  want %s\n  got  %s\n  want lint:\n%s  got lint:\n%s\n", n, show(inp).c_str(), c->arr[1]->s.c_str(),
				pr.json ? toString(*pr.json).c_str() : "(none)", want.c_str(), got.c_str());
		}
		else if (mode == "jsonl") {
			ParserOptions po;
			po.loggerLevel = Severity::JSON5;
			ParseResult pr = parseJsonLines(inp, po);
			JP desired = parseLoose(c->arr[1]->s);
			bool ok = desired && pr.json && tryEquals(*desired, *pr.json);
			if (ok) { ++pass; continue; }
			++failed;
			printf("FAIL %d: %s\n  want %s\n  got  %s\n", n, show(inp).c_str(), c->arr[1]->s.c_str(), pr.json ? toString(*pr.json).c_str() : "(none)");
			for (auto& l : pr.lint) printf("    lint: %s at %lld\n", l.message.c_str(), (long long)l.pos);
		}
		else if (mode == "tab") {
			JP json = parseLoose(inp), desired = parseLoose(c->arr[1]->s);
			std::string got;
			bool ok = false;
			try {
				JP t = buildTable(json, TabStrategy::Default, c->arr[2]->s);
				got = toString(*t);
				ok = tryEquals(*t, *desired);
			}
			catch (const std::exception& e) { got = std::string("EXCEPTION ") + e.what(); }
			if (ok) { ++pass; continue; }
			++failed;
			printf("FAIL %d: %s\n  want %s\n  got  %s\n", n, inp.c_str(), toString(*desired).c_str(), got.c_str());
		}
		else if (mode == "csv") {
			JP json = parseLoose(inp);
			const std::string& want = c->arr[1]->s;
			char delim = c->arr[2]->s[0], quote = c->arr[3]->s[0];
			std::vector<std::string> header;
			bool hasHeader = c->arr[4]->type == ARR;
			if (hasHeader) for (auto& h : c->arr[4]->arr) header.push_back(h->s);
			bool boolsAsInts = c->arr[5]->b;
			const std::string& eol = c->arr[6]->s;
			std::string got;
			try { got = tableToCsv(json, delim, quote, eol, boolsAsInts, false, hasHeader ? &header : nullptr); }
			catch (const std::exception& e) { got = std::string("EXCEPTION ") + e.what(); }
			if (got == want) { ++pass; continue; }
			++failed;
			printf("FAIL %d: %s\n  want %s\n  got  %s\n", n, inp.c_str(), show(want).c_str(), show(got).c_str());
		}
	}
	printf("\n%s: %d passed, %d failed\n", mode.c_str(), pass, failed);
	return failed ? 1 : 0;
}
