// JsonTools for Notepad++ for Linux: JSON Schema validation (see schema_validator.h).
#include "schema_validator.h"
#include <glib.h>
#include <cmath>
#include <cstring>

namespace jt {

namespace {

const int MAX_DEPTH = 200;

std::string numStr(double d)
{
	if (std::isfinite(d) && std::floor(d) == d && std::fabs(d) < 1e15) return std::to_string((long long)d);
	return doubleToString(d);
}

bool isIdent(const std::string& k)
{
	if (k.empty() || !(isalpha((unsigned char)k[0]) || k[0] == '_' || k[0] == '$')) return false;
	for (unsigned char c : k) if (!(isalnum(c) || c == '_' || c == '$' || c == '-')) return false;
	return true;
}

std::string keyPath(const std::string& path, const std::string& key)
{
	if (isIdent(key)) return path.empty() ? key : path + "." + key;
	return path + "[" + strToString(key, true) + "]";
}

std::string indexPath(const std::string& path, size_t i) { return path + "[" + std::to_string(i) + "]"; }

const JNode* get(const JNode& schema, const char* key)
{
	if (schema.type != OBJ) return nullptr;
	JP v = schema.obj.get(key);
	return v.get();
}

bool getNum(const JNode& schema, const char* key, double& out)
{
	const JNode* n = get(schema, key);
	if (!n || !(n->type == INT || n->type == FLOAT)) return false;
	out = n->asDouble();
	return true;
}

bool typeMatches(const JNode& x, const std::string& t)
{
	if (t == "integer") return x.type == INT || (x.type == FLOAT && std::isfinite(x.d) && std::floor(x.d) == x.d);
	if (t == "number") return x.type == INT || x.type == FLOAT;
	if (t == "string") return x.type == STR;
	if (t == "boolean") return x.type == BOOL;
	if (t == "null") return x.type == NUL;
	if (t == "array") return x.type == ARR;
	if (t == "object") return x.type == OBJ;
	throw SchemaException("Unknown type \"" + t + "\" in schema");
}

std::string percentDecode(const std::string& s)
{
	std::string out;
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
			out += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
			i += 2;
		}
		else out += s[i];
	}
	return out;
}

const JNode* walkPointer(const JNode* n, const std::string& pointer)
{
	size_t p = 0;
	while (n && p < pointer.size()) {
		if (pointer[p] != '/') return nullptr;
		size_t e = pointer.find('/', p + 1);
		std::string tok = pointer.substr(p + 1, e == std::string::npos ? std::string::npos : e - p - 1);
		std::string key;
		for (size_t i = 0; i < tok.size(); ++i) {
			if (tok[i] == '~' && i + 1 < tok.size()) { key += tok[i + 1] == '1' ? '/' : '~'; ++i; }
			else key += tok[i];
		}
		key = percentDecode(key);
		if (n->type == OBJ) { JP c = n->obj.get(key); n = c.get(); }
		else if (n->type == ARR) {
			char* end = nullptr;
			unsigned long idx = strtoul(key.c_str(), &end, 10);
			n = (end && !*end && idx < n->arr.size()) ? n->arr[idx].get() : nullptr;
		}
		else return nullptr;
		if (e == std::string::npos) break;
		p = e;
	}
	return n;
}

std::string resolveUri(const std::string& base, const std::string& rel)
{
	if (rel.empty()) return base;
	if (rel[0] == '/' || rel.find("://") != std::string::npos) return rel;
	size_t slash = base.rfind('/');
	return slash == std::string::npos ? rel : base.substr(0, slash + 1) + rel;
}

}  // namespace

struct SchemaValidator::Run {
	std::vector<SchemaError>* errors;
	size_t maxErrors;
	bool full() const { return errors->size() >= maxErrors; }
	void add(const std::string& msg, const JNode& x, const std::string& path)
	{
		if (!full()) errors->push_back({ msg, x.position, path });
	}
};

SchemaValidator::SchemaValidator(JP schema, Loader loader, std::string baseUri)
	: root_{ baseUri, std::move(schema) }, loader_(std::move(loader))
{
	if (!root_.root || !(root_.root->type == OBJ || root_.root->type == BOOL))
		throw SchemaException("JSON schema must be an object or boolean, got type " + (root_.root ? dtypeName(root_.root->type) : std::string("nothing")));
	if (!baseUri.empty()) docs_[baseUri] = root_.root;
}

std::shared_ptr<Regex> SchemaValidator::regex(const std::string& pattern)
{
	auto it = regexes_.find(pattern);
	if (it != regexes_.end()) return it->second;
	std::shared_ptr<Regex> r;
	try { r = std::make_shared<Regex>(pattern); }
	catch (const std::exception& e) { throw SchemaException(e.what()); }
	regexes_[pattern] = r;
	return r;
}

const JNode* SchemaValidator::resolveRef(const std::string& ref, const Doc& from, Doc& to)
{
	size_t hash = ref.find('#');
	if (hash == std::string::npos) {
		// upstream JsonTools: a bare name ("bar", "definitions/bar") names a definition of this document
		std::string name = ref.substr(ref.rfind('/') + 1);
		for (const char* defs : { "definitions", "$defs" }) {
			const JNode* d = get(*from.root, defs);
			if (d && d->type == OBJ) { JP t = d->obj.get(name); if (t) { to = from; return t.get(); } }
		}
	}
	std::string uriPart = ref.substr(0, hash);
	std::string fragment = hash == std::string::npos ? "" : percentDecode(ref.substr(hash + 1));
	to = from;
	if (!uriPart.empty()) {
		std::string uri = resolveUri(from.uri, uriPart);
		auto it = docs_.find(uri);
		JP doc;
		if (it != docs_.end()) doc = it->second;
		else {
			if (loader_) doc = loader_(uri);
			if (!doc) throw SchemaException("\"$ref\" " + ref + " refers to a schema document that could not be loaded (" + uri + ")");
			docs_[uri] = doc;
		}
		to = Doc{ uri, doc };
	}
	if (fragment.empty()) return to.root.get();
	const JNode* target = nullptr;
	if (fragment[0] == '/') target = walkPointer(to.root.get(), fragment);
	if (!target) {
		// as upstream: the last part of the reference names a definition
		std::string name = fragment.substr(fragment.rfind('/') + 1);
		for (const char* defs : { "definitions", "$defs" }) {
			const JNode* d = get(*to.root, defs);
			if (d && d->type == OBJ) { JP t = d->obj.get(name); if (t) { target = t.get(); break; } }
		}
	}
	if (!target) throw SchemaException("\"$ref\" " + ref + " does not point to a definition in the schema");
	return target;
}

bool SchemaValidator::check(const JNode& x, const JNode& schema, const Doc& doc, Run& run, const std::string& path, int depth)
{
	if (run.full()) return false;
	if (depth > MAX_DEPTH) {
		run.add("validation has a maximum depth of " + std::to_string(MAX_DEPTH), x, path);
		return false;
	}
	if (schema.type == BOOL) {
		if (schema.b) return true;
		run.add("the schema is false, so nothing will validate.", x, path);
		return false;
	}
	if (schema.type != OBJ) throw SchemaException("JSON schema must be an object or boolean, got type " + dtypeName(schema.type));
	if (schema.obj.size() == 0) return true;
	size_t before = run.errors->size();
	auto ok = [&]() { return run.errors->size() == before; };
	// a sub-check whose problems are not reported
	auto quiet = [&](const JNode& sub, const Doc& d, std::vector<SchemaError>* out = nullptr) {
		std::vector<SchemaError> tmp;
		Run r{ out ? out : &tmp, 50 };
		return check(x, sub, d, r, path, depth + 1);
	};

	// $ref (its siblings are checked too, as in 2019-09 and later)
	if (const JNode* ref = get(schema, "$ref")) {
		if (ref->type != STR) throw SchemaException("\"$ref\" must be a string");
		Doc target;
		const JNode* s = resolveRef(ref->s, doc, target);
		check(x, *s, target, run, path, depth + 1);
	}

	// type
	if (const JNode* t = get(schema, "type")) {
		bool match = false;
		if (t->type == STR) match = typeMatches(x, t->s);
		else if (t->type == ARR) { for (auto& tn : t->arr) if (tn->type == STR && typeMatches(x, tn->s)) { match = true; break; } }
		else throw SchemaException("\"type\" must be a string or an array of strings");
		if (!match) {
			if (t->type == STR) run.add("found type " + dtypeName(x.type) + ", expected type " + t->s + ".", x, path);
			else run.add("found type " + dtypeName(x.type) + ", expected one of the types " + toString(*t) + ".", x, path);
			return false;   // the other keywords would only add noise
		}
	}

	// enum / const
	if (const JNode* e = get(schema, "enum")) {
		bool found = false;
		if (e->type == ARR) for (auto& m : e->arr) if (tryEquals(*m, x)) { found = true; break; }
		if (!found) run.add("found value " + toString(x) + ", but the only allowed values are " + toString(*e) + ".", x, path);
	}
	if (const JNode* c = get(schema, "const")) {
		if (!tryEquals(*c, x)) run.add("found value " + toString(x) + ", but the only allowed value is " + toString(*c) + ".", x, path);
	}

	// combinators
	if (const JNode* all = get(schema, "allOf")) {
		if (all->type == ARR) for (auto& s : all->arr) check(x, *s, doc, run, path, depth + 1);
	}
	auto reportNoMatch = [&](const JNode& options, const char* kw) {
		// report the problems of the option that came closest, after a summary
		std::vector<SchemaError> best;
		bool haveBest = false, allTypeErrors = true;
		for (auto& s : options.arr) {
			std::vector<SchemaError> errs;
			quiet(*s, doc, &errs);
			const JNode* st = get(*s, "type");
			if (!(st && errs.size() == 1 && errs[0].path == path && errs[0].message.compare(0, 11, "found type ") == 0)) allTypeErrors = false;
			if (!haveBest || errs.size() < best.size()) { best = errs; haveBest = true; }
		}
		if (allTypeErrors) {
			// e.g. Kubernetes' int-or-string: "found type boolean, expected one of the types ["integer", "string"]."
			JNode types;
			types.type = ARR;
			for (auto& s : options.arr) types.arr.push_back(get(*s, "type")->type == STR ? mkStr(get(*s, "type")->s) : copyNode(s->obj.get("type")));
			run.add("found type " + dtypeName(x.type) + ", expected one of the types " + toString(types) + ".", x, path);
			return;
		}
		run.add(std::string("value does not match any of the \"") + kw + "\" schemas; the closest one reports:", x, path);
		for (auto& e : best) if (!run.full()) run.errors->push_back(e);
	};
	if (const JNode* any = get(schema, "anyOf")) {
		if (any->type == ARR) {
			bool matched = false;
			for (auto& s : any->arr) if (quiet(*s, doc)) { matched = true; break; }
			if (!matched) reportNoMatch(*any, "anyOf");
		}
	}
	if (const JNode* one = get(schema, "oneOf")) {
		if (one->type == ARR) {
			int matches = 0;
			for (auto& s : one->arr) if (quiet(*s, doc)) ++matches;
			if (matches == 0) reportNoMatch(*one, "oneOf");
			else if (matches > 1) run.add("value matches " + std::to_string(matches) + " of the \"oneOf\" schemas, but it must match exactly one", x, path);
		}
	}
	if (const JNode* n = get(schema, "not")) {
		if (quiet(*n, doc)) run.add("value must not match the \"not\" schema " + toString(*n), x, path);
	}
	if (const JNode* i = get(schema, "if")) {
		bool cond = quiet(*i, doc);
		const JNode* branch = get(schema, cond ? "then" : "else");
		if (branch) check(x, *branch, doc, run, path, depth + 1);
	}

	// arrays
	if (x.type == ARR) {
		size_t len = x.arr.size();
		double mn, mx;
		if (getNum(schema, "minItems", mn) && (double)len < mn)
			run.add("array required to have at least " + numStr(mn) + " items, but it has " + std::to_string(len) + " items.", x, path);
		if (getNum(schema, "maxItems", mx) && (double)len > mx)
			run.add("array required to have no more than " + numStr(mx) + " items, but it has " + std::to_string(len) + " items.", x, path);
		size_t restFrom = 0;
		const JNode* prefix = get(schema, "prefixItems");
		const JNode* items = get(schema, "items");
		const JNode* contains = get(schema, "contains");
		// as upstream JsonTools: items that match "contains" don't have to match "items"
		std::vector<bool> matchesContains(len, false);
		size_t containsCount = 0;
		if (contains) {
			for (size_t k = 0; k < len; ++k) {
				std::vector<SchemaError> tmp;
				Run r{ &tmp, 1 };
				if (check(*x.arr[k], *contains, doc, r, path, depth + 1)) { matchesContains[k] = true; ++containsCount; }
			}
		}
		if (prefix && prefix->type == ARR) {
			for (size_t k = 0; k < len && k < prefix->arr.size(); ++k) check(*x.arr[k], *prefix->arr[k], doc, run, indexPath(path, k), depth + 1);
			restFrom = prefix->arr.size();
		}
		if (items && items->type == ARR) {
			// draft-07 tuple validation
			for (size_t k = 0; k < len && k < items->arr.size(); ++k) check(*x.arr[k], *items->arr[k], doc, run, indexPath(path, k), depth + 1);
			if (const JNode* addl = get(schema, "additionalItems"))
				for (size_t k = items->arr.size(); k < len; ++k) check(*x.arr[k], *addl, doc, run, indexPath(path, k), depth + 1);
		}
		else if (items) {
			for (size_t k = restFrom; k < len && !run.full(); ++k)
				if (!matchesContains[k]) check(*x.arr[k], *items, doc, run, indexPath(path, k), depth + 1);
		}
		if (contains) {
			double minC = 1, maxC = INFINITY;
			getNum(schema, "minContains", minC);
			bool hasMax = getNum(schema, "maxContains", maxC);
			size_t count = containsCount;
			if ((double)count < minC || (double)count > maxC) {
				if (hasMax) run.add("Array must have between " + numStr(minC) + " and " + numStr(maxC) + " items that match \"contains\" schema " + toString(*contains), x, path);
				else run.add("Array must have at least " + numStr(minC) + " items that match \"contains\" schema " + toString(*contains), x, path);
			}
		}
		if (const JNode* u = get(schema, "uniqueItems")) {
			if (u->type == BOOL && u->b) {
				bool dup = false;
				for (size_t a = 0; a < len && !dup; ++a)
					for (size_t b = a + 1; b < len; ++b)
						if (tryEquals(*x.arr[a], *x.arr[b])) {
							run.add("array items must be unique, but items " + std::to_string(a) + " and " + std::to_string(b) + " are equal", x, path);
							dup = true;
							break;
						}
			}
		}
	}

	// objects
	if (x.type == OBJ) {
		if (const JNode* req = get(schema, "required")) {
			if (req->type == ARR)
				for (auto& k : req->arr)
					if (k->type == STR && !x.obj.has(k->s)) run.add("object missing \"required\" key " + k->s, x, path);
		}
		double mn, mx;
		if (getNum(schema, "minProperties", mn) && (double)x.obj.size() < mn)
			run.add("object required to have at least " + numStr(mn) + " properties, but it has " + std::to_string(x.obj.size()), x, path);
		if (getNum(schema, "maxProperties", mx) && (double)x.obj.size() > mx)
			run.add("object required to have no more than " + numStr(mx) + " properties, but it has " + std::to_string(x.obj.size()), x, path);
		const JNode* props = get(schema, "properties");
		const JNode* patProps = get(schema, "patternProperties");
		const JNode* addl = get(schema, "additionalProperties");
		const JNode* names = get(schema, "propertyNames");
		for (auto& kv : x.obj.items) {
			if (run.full()) break;
			const std::string& key = kv.first;
			const JNode& v = *kv.second;
			std::string vpath = keyPath(path, key);
			bool matched = false;
			if (props && props->type == OBJ) {
				JP ps = props->obj.get(key);
				if (ps) { matched = true; check(v, *ps, doc, run, vpath, depth + 1); }
			}
			if (patProps && patProps->type == OBJ) {
				for (auto& pp : patProps->obj.items) {
					size_t ms, me;
					if (regex(pp.first)->search(key, ms, me)) { matched = true; check(v, *pp.second, doc, run, vpath, depth + 1); }
				}
			}
			if (!matched && addl) {
				if (addl->type == BOOL) {
					if (!addl->b) run.add("Key \"" + key + "\" didn't match additionalProperties schema", v, vpath);
				}
				else {
					size_t n0 = run.errors->size();
					check(v, *addl, doc, run, vpath, depth + 1);
					if (run.errors->size() > n0) run.add("Key \"" + key + "\" didn't match additionalProperties schema", v, vpath);
				}
			}
			if (names) {
				JNode keyNode;
				keyNode.type = STR;
				keyNode.s = key;
				keyNode.position = v.position;
				std::vector<SchemaError> tmp;
				Run r{ &tmp, 5 };
				if (!check(keyNode, *names, doc, r, vpath, depth + 1))
					run.add("property name \"" + key + "\" does not match the \"propertyNames\" schema" + (tmp.empty() ? "" : ": " + tmp[0].message), v, vpath);
			}
		}
		// dependencies (draft-07) / dependentRequired / dependentSchemas
		auto depReq = [&](const JNode* deps) {
			if (!deps || deps->type != OBJ) return;
			for (auto& d : deps->obj.items) {
				if (!x.obj.has(d.first)) continue;
				if (d.second->type == ARR) {
					for (auto& k : d.second->arr)
						if (k->type == STR && !x.obj.has(k->s)) run.add("object has key \"" + d.first + "\", so it must also have key \"" + k->s + "\"", x, path);
				}
				else check(x, *d.second, doc, run, path, depth + 1);
			}
		};
		depReq(get(schema, "dependencies"));
		depReq(get(schema, "dependentRequired"));
		depReq(get(schema, "dependentSchemas"));
	}

	// strings
	if (x.type == STR) {
		double mn, mx;
		long len = g_utf8_strlen(x.s.c_str(), (gssize)x.s.size());
		if (getNum(schema, "minLength", mn) && (double)len < mn)
			run.add("string " + x.s + " had less than minLength " + numStr(mn), x, path);
		if (getNum(schema, "maxLength", mx) && (double)len > mx)
			run.add("string " + x.s + " had greater than maxLength " + numStr(mx), x, path);
		if (const JNode* pat = get(schema, "pattern")) {
			size_t ms, me;
			if (pat->type == STR && !regex(pat->s)->search(x.s, ms, me))
				run.add("string '" + x.s + "' does not match regex '" + pat->s + "'", x, path);
		}
	}

	// numbers
	if (x.type == INT || x.type == FLOAT) {
		double v = x.asDouble(), lim;
		const JNode* exMinN = get(schema, "exclusiveMinimum");
		const JNode* exMaxN = get(schema, "exclusiveMaximum");
		bool draft4ExMin = exMinN && exMinN->type == BOOL && exMinN->b;
		bool draft4ExMax = exMaxN && exMaxN->type == BOOL && exMaxN->b;
		if (getNum(schema, "minimum", lim)) {
			if (draft4ExMin ? v <= lim : v < lim)
				run.add(draft4ExMin ? "number " + numStr(v) + " less than or equal to exclusive minimum " + numStr(lim)
				                    : "number " + numStr(v) + " less than minimum " + numStr(lim), x, path);
		}
		if (getNum(schema, "maximum", lim)) {
			if (draft4ExMax ? v >= lim : v > lim)
				run.add(draft4ExMax ? "number " + numStr(v) + " greater than or equal to exclusive maximum " + numStr(lim)
				                    : "number " + numStr(v) + " greater than maximum " + numStr(lim), x, path);
		}
		if (getNum(schema, "exclusiveMinimum", lim) && v <= lim)
			run.add("number " + numStr(v) + " less than or equal to exclusive minimum " + numStr(lim), x, path);
		if (getNum(schema, "exclusiveMaximum", lim) && v >= lim)
			run.add("number " + numStr(v) + " greater than or equal to exclusive maximum " + numStr(lim), x, path);
		if (getNum(schema, "multipleOf", lim) && lim > 0) {
			double q = v / lim;
			if (std::fabs(q - std::nearbyint(q)) > 1e-9 * std::max(1.0, std::fabs(q)))
				run.add("number " + numStr(v) + " is not a multiple of " + numStr(lim), x, path);
		}
	}
	return ok();
}

bool SchemaValidator::validate(const JP& json, std::vector<SchemaError>& errors, size_t maxErrors)
{
	Run run{ &errors, maxErrors };
	size_t before = errors.size();
	check(*json, *root_.root, root_, run, "", 0);
	return errors.size() == before;
}

bool validateSchema(const JP& json, const JP& schema, std::vector<SchemaError>& errors, size_t maxErrors)
{
	SchemaValidator v(schema);
	return v.validate(json, errors, maxErrors);
}

}  // namespace jt
