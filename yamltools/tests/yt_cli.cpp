// Command-line access to YAML Tools' checks, for tests:
//   yt_cli lint FILE         yamllint's parsable format: FILE:LINE:COL: [LEVEL] MESSAGE (RULE)
//   yt_cli k8s FILE [cache]  Kubernetes checks (+ schemas, downloaded into cache)
//   yt_cli fix FILE          the text with wrapped base64 values joined
#include "../linux/src/k8s.h"
#include "../linux/src/yaml_lint.h"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace yt;

int main(int argc, char** argv)
{
	if (argc < 3) { fprintf(stderr, "usage: yt_cli lint|k8s|fix FILE [cache]\n"); return 2; }
	std::ifstream f(argv[2], std::ios::binary);
	std::stringstream ss;
	ss << f.rdbuf();
	std::string text = ss.str(), cmd = argv[1];
	YamlStream ys = loadYaml(text);
	std::vector<Problem> ps;
	if (cmd == "lint") {
		LintConfig cfg;
		ps = lintYaml(text, cfg, ys);
	}
	else if (cmd == "k8s" || cmd == "fix") {
		SchemaStore store;
		if (argc > 3) store.cacheDir = argv[3];
		K8sOptions o;
		o.schemas = cmd == "k8s";
		std::vector<Fix> fixes;
		ps = checkKubernetes(text, ys, o, &store, &fixes);
		if (ys.syntaxError) ps.insert(ps.begin(), ys.error);
		if (cmd == "fix") { std::cout << applyFixes(text, fixes); return 0; }
	}
	for (auto& p : ps)
		printf("%s:%d:%d: [%s] %s (%s)%s\n", argv[2], p.line, p.col, p.level.c_str(), p.message.c_str(), p.rule.c_str(),
			cmd == "k8s" ? (" doc " + std::to_string(p.doc)).c_str() : "");
	return 0;
}
