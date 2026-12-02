// Runs JSON Schema validation cases extracted from upstream's JsonSchemaValidatorTests.cs
// ([json, schema, shouldValidate] triples), plus upstream's tweet and kitchen-sink files.
// Usage: schema_test cases.json [testfiles-dir]
#include "../linux/src/json_parser.h"
#include "../linux/src/schema_validator.h"
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace jt;

static std::string readFile(const std::string& path)
{
	std::ifstream f(path);
	std::stringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

static JP parse(const std::string& s)
{
	ParserOptions po;
	po.loggerLevel = Severity::FATAL;
	return parseJson(s, po).json;
}

static int pass = 0, failed = 0;

static void run(const std::string& json, const std::string& schema, bool shouldValidate, const std::string& label)
{
	JP j = parse(json), s = parse(schema);
	if (!j || !s) { ++failed; printf("FAIL (unparseable) %s\n", label.c_str()); return; }
	std::vector<SchemaError> errs;
	bool ok;
	try { ok = validateSchema(j, s, errs, 1000); }
	catch (const std::exception& e) { ++failed; printf("FAIL %s: exception %s\n", label.c_str(), e.what()); return; }
	if (ok == shouldValidate) { ++pass; return; }
	++failed;
	printf("FAIL %s\n  json:   %.300s\n  schema: %.300s\n  expected %s, got %s\n", label.c_str(), json.c_str(), schema.c_str(),
		shouldValidate ? "valid" : "invalid", ok ? "valid" : "invalid");
	for (auto& e : errs) printf("    %s: %s (pos %lld)\n", e.path.c_str(), e.message.c_str(), (long long)e.pos);
}

int main(int argc, char** argv)
{
	if (argc < 2) { fprintf(stderr, "usage: schema_test cases.json [testfiles-dir]\n"); return 2; }
	JP cases = parse(readFile(argv[1]));
	int n = 0;
	for (auto& c : cases->arr) run(c->arr[0]->s, c->arr[1]->s, c->arr[2]->b, "case " + std::to_string(n++));
	// the basic type matrix from the start of upstream's test
	const char* jsons[] = { "[]", "{}", "1", "0.5", "null", "false", "\"a\"" };
	const char* types[] = { "array", "object", "integer", "number", "null", "boolean", "string" };
	for (int a = 0; a < 7; ++a) {
		run(jsons[a], "{}", true, std::string("empty schema ") + jsons[a]);
		run(jsons[a], "true", true, std::string("true schema ") + jsons[a]);
		for (int b = 0; b < 7; ++b) {
			bool should = a == b || (a == 2 && b == 3);   // integers are numbers
			run(jsons[a], std::string("{\"type\": \"") + types[b] + "\"}", should, std::string(jsons[a]) + " vs " + types[b]);
		}
	}
	if (argc > 2) {
		std::string dir = argv[2];
		run(readFile(dir + "/random_tweet.json"), readFile(dir + "/tweet_schema.json"), true, "random_tweet");
		run(readFile(dir + "/small/kitchen_sink_example.json"), readFile(dir + "/small/kitchen_sink_schema.json"), true, "kitchen_sink");
	}
	printf("\n%d passed, %d failed\n", pass, failed);
	return failed ? 1 : 0;
}
