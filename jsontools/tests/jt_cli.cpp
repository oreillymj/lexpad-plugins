// Command-line access to the JsonTools engine for tests:
//   jt_cli yaml FILE.json [indent]     -> YAML on stdout
//   jt_cli csv FILE.json [d|r|n|s]     -> CSV on stdout
//   jt_cli query FILE.json QUERY       -> RemesPath result (compact)
//   jt_cli pretty FILE.json [g|w|p|c|m] -> formatted JSON
#include "../linux/src/json_parser.h"
#include "../linux/src/remespath.h"
#include "../linux/src/tabularizer.h"
#include "../linux/src/yaml_dump.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace jt;

int main(int argc, char** argv)
{
	if (argc < 3) { fprintf(stderr, "usage: jt_cli yaml|csv|query|pretty FILE [arg]\n"); return 2; }
	std::ifstream f(argv[2]);
	std::stringstream ss;
	ss << f.rdbuf();
	ParserOptions po;
	po.loggerLevel = Severity::FATAL;
	ParseResult pr = parseJson(ss.str(), po);
	if (!pr.json) { fprintf(stderr, "parse error\n"); return 1; }
	std::string cmd = argv[1];
	try {
		if (cmd == "yaml") std::cout << dumpYaml(*pr.json, argc > 3 ? atoi(argv[3]) : 2);
		else if (cmd == "csv") {
			char s = argc > 3 ? argv[3][0] : 'd';
			TabStrategy st = s == 'r' ? TabStrategy::FullRecursive : s == 'n' ? TabStrategy::NoRecursion : s == 's' ? TabStrategy::StringifyIterables : TabStrategy::Default;
			std::cout << tableToCsv(buildTable(pr.json, st));
		}
		else if (cmd == "query") std::cout << toString(*remesSearch(argv[3], pr.json)) << "\n";
		else if (cmd == "pretty") {
			FormatOptions fo;
			char s = argc > 3 ? argv[3][0] : 'g';
			fo.style = s == 'w' ? PrintStyle::Whitesmith : s == 'p' ? PrintStyle::PPrint : s == 'c' ? PrintStyle::Compact : s == 'm' ? PrintStyle::Minimal : PrintStyle::Google;
			std::cout << format(*pr.json, fo) << "\n";
		}
		else { fprintf(stderr, "unknown command\n"); return 2; }
	}
	catch (const std::exception& e) { fprintf(stderr, "error: %s\n", e.what()); return 1; }
	return 0;
}
