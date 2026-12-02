// JsonTools for Notepad++ for Linux: JSON Schema validation.
// Covers what JsonTools' JsonSchemaValidator (Apache-2.0) does, with its messages where the
// keywords overlap, and goes further so that real-world schemas (Kubernetes, OpenAPI-derived)
// validate correctly: every applicable keyword is checked (not just one of enum/type/anyOf),
// type arrays combine with the other keywords, and oneOf/allOf/not/if-then-else, const,
// prefixItems/tuple items, uniqueItems, multipleOf, property-count limits, propertyNames,
// dependencies and $ref to JSON pointers in this or another schema document are supported.
#pragma once

#include "jnode.h"
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace jt {

struct SchemaError {
	std::string message;
	int64_t pos;          // position of the offending JSON element
	std::string path;     // e.g. "spec.template.spec.containers[0].image" ("" = the root)
};

struct SchemaException : std::runtime_error {
	using std::runtime_error::runtime_error;
};

class SchemaValidator {
public:
	// loads another schema document for a $ref such as "_definitions.json#/definitions/x";
	// receives the reference resolved against the referring document's URI; nullptr if not found
	using Loader = std::function<JP(const std::string& uri)>;

	explicit SchemaValidator(JP schema, Loader loader = nullptr, std::string baseUri = "");

	// true if json validates; problems are appended to errors (at most maxErrors of them).
	// Throws SchemaException if the schema itself is unusable (e.g. a $ref that can't be resolved).
	bool validate(const JP& json, std::vector<SchemaError>& errors, size_t maxErrors = 1000);

private:
	struct Doc { std::string uri; JP root; };
	struct Run;
	bool check(const JNode& x, const JNode& schema, const Doc& doc, Run& run, const std::string& path, int depth);
	const JNode* resolveRef(const std::string& ref, const Doc& from, Doc& to);
	std::shared_ptr<Regex> regex(const std::string& pattern);

	Doc root_;
	Loader loader_;
	std::map<std::string, JP> docs_;
	std::map<std::string, std::shared_ptr<Regex>> regexes_;
};

// convenience: validate with a parsed schema
bool validateSchema(const JP& json, const JP& schema, std::vector<SchemaError>& errors, size_t maxErrors = 1000);

}  // namespace jt
