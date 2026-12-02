// YAML Tools for Notepad++ for Linux: Kubernetes manifest checks.
// Every document of a multi-document file ("---" separated, as kubectl apply takes them) is a
// separate resource and is checked on its own; duplicates are found across documents.
//   - structure: apiVersion, kind and metadata.name (or generateName) present; List items
//   - names: RFC 1123 subdomain / label rules (metadata.name, namespace, container names)
//   - labels, selectors and annotations: qualified-name keys, string values (63 chars for labels)
//   - base64 fields (Secret data, ConfigMap binaryData, caBundle, kubeconfig *-data): must be
//     valid base64 on one line; wrapped values can be fixed in place
//   - JSON Schema validation against the Kubernetes OpenAPI schemas (yannh/kubernetes-json-schema,
//     "strict": unknown fields are errors) and the CRDs catalog (datreeio/CRDs-catalog),
//     downloaded on first use with curl and cached
#pragma once

#include "yaml_doc.h"
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace yt {

struct Fix {
	size_t start, end;           // byte range to replace
	std::string replacement;
	int line;
	std::string what;
};

class SchemaStore {
public:
	std::string cacheDir;            // e.g. ~/.notepadpp-linux/cache/yaml-tools/schemas
	std::string k8sVersion = "master";   // "master" or e.g. "v1.31.0"
	bool strict = true;
	bool download = true;
	bool crdCatalog = true;

	// the schema for apiVersion/kind; nullptr if there is none. `source` says where it came
	// from (or why there is none); networkError is set when a download failed (not a 404)
	jt::JP get(const std::string& apiVersion, const std::string& kind, std::string& source, bool& networkError);
	void clearCache();

private:
	std::map<std::string, jt::JP> mem_;
	std::set<std::string> missing_;
	std::string fetch(const std::string& url, const std::string& file, bool& notFound, bool& netError);
};

struct K8sOptions {
	bool names = true;
	bool labels = true;
	bool base64 = true;
	bool duplicates = true;
	bool schemas = true;
};

// problems (rule names start with "k8s-" or are "schema"); fixes for wrapped base64 values
std::vector<Problem> checkKubernetes(const std::string& text, const YamlStream& stream, const K8sOptions& opt,
	SchemaStore* schemas, std::vector<Fix>* fixes);

// applies fixes (non-overlapping) and returns the new text
std::string applyFixes(const std::string& text, std::vector<Fix> fixes);

}  // namespace yt
