// YAML Tools for Notepad++ for Linux: Kubernetes manifest checks (see k8s.h).
#include "k8s.h"
#include "json_parser.h"
#include "schema_validator.h"
#include <yaml.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/wait.h>
#include <algorithm>
#include <cstring>
#include <functional>

namespace yt {

using namespace jt;

namespace {

bool matches(const char* pattern, const std::string& s)
{
	return g_regex_match_simple(pattern, s.c_str(), (GRegexCompileFlags)0, (GRegexMatchFlags)0);
}

const char* SUBDOMAIN_RE = "^[a-z0-9]([-a-z0-9]*[a-z0-9])?(\\.[a-z0-9]([-a-z0-9]*[a-z0-9])?)*$";
const char* LABEL_RE = "^[a-z0-9]([-a-z0-9]*[a-z0-9])?$";
const char* QNAME_RE = "^([A-Za-z0-9][-A-Za-z0-9_.]*)?[A-Za-z0-9]$";

std::string subdomainProblem(const std::string& v)
{
	if (v.size() > 253) return "must be no more than 253 characters";
	if (!matches(SUBDOMAIN_RE, v))
		return "a lowercase RFC 1123 subdomain must consist of lower case alphanumeric characters, '-' or '.', "
		       "and must start and end with an alphanumeric character (e.g. 'example.com')";
	return "";
}

std::string labelNameProblem(const std::string& v)
{
	if (v.size() > 63) return "must be no more than 63 characters";
	if (!matches(LABEL_RE, v))
		return "a lowercase RFC 1123 label must consist of lower case alphanumeric characters or '-', "
		       "and must start and end with an alphanumeric character (e.g. 'my-name')";
	return "";
}

// a label/annotation key: [prefix/]name
std::string qualifiedNameProblem(const std::string& k)
{
	std::string prefix, name = k;
	size_t slash = k.find('/');
	if (slash != std::string::npos) {
		prefix = k.substr(0, slash);
		name = k.substr(slash + 1);
		if (prefix.empty()) return "prefix part must be non-empty";
		std::string p = subdomainProblem(prefix);
		if (!p.empty()) return "prefix part " + p;
		if (name.find('/') != std::string::npos) return "a qualified name may contain at most one '/'";
	}
	if (name.empty()) return "name part must be non-empty";
	if (name.size() > 63) return "name part must be no more than 63 characters";
	if (!matches(QNAME_RE, name))
		return "name part must consist of alphanumeric characters, '-', '_' or '.', and must start and end with an alphanumeric character";
	return "";
}

std::string labelValueProblem(const std::string& v)
{
	if (v.size() > 63) return "must be no more than 63 characters";
	if (!v.empty() && !matches(QNAME_RE, v))
		return "a valid label value must be an empty string or consist of alphanumeric characters, '-', '_' or '.', "
		       "and must start and end with an alphanumeric character";
	return "";
}

bool isBase64(const std::string& s)
{
	if (s.size() % 4) return false;
	size_t pad = 0;
	for (size_t i = 0; i < s.size(); ++i) {
		char c = s[i];
		if (c == '=') { ++pad; if (i < s.size() - 2) return false; continue; }
		if (pad) return false;
		if (!(isalnum((unsigned char)c) || c == '+' || c == '/')) return false;
	}
	return pad <= 2;
}

std::string typeName(const JNode& n) { return dtypeName(n.type); }

struct Checker {
	const std::string& text;
	const K8sOptions& opt;
	SchemaStore* schemas;
	std::vector<Fix>* fixes;
	LineIndex li;
	std::vector<Problem> out;
	const YamlDocument* doc = nullptr;
	std::set<std::string> reportedMissingSchema;
	bool reportedNetwork = false;
	struct Seen { int doc; int line; };
	std::map<std::string, Seen> resources;

	Checker(const std::string& t, const K8sOptions& o, SchemaStore* s, std::vector<Fix>* f) : text(t), opt(o), schemas(s), fixes(f), li(t) {}

	void add(const JNode* at, const char* level, const char* rule, const std::string& msg, size_t fallback = 0)
	{
		Problem p;
		p.doc = doc ? doc->index : 0;
		p.pos = at ? (size_t)at->position : fallback;
		// a mapping value: report it at its key's line
		if (at && doc) {
			auto k = doc->keyLines.find(at);
			if (k != doc->keyLines.end() && !(at->type == STR || at->isNum() || at->type == BOOL)) p.pos = li.offset(k->second.first - 1, k->second.second - 1);
		}
		p.line = li.lineOf(p.pos);
		p.col = li.colOf(p.pos);
		p.level = level;
		p.rule = rule;
		p.message = msg;
		out.push_back(p);
	}

	JP field(const JP& obj, const char* k) { return obj && obj->type == OBJ ? obj->obj.get(k) : nullptr; }

	void checkName(const JP& v, const std::string& what, bool label)
	{
		if (!v) return;
		if (v->type != STR) { add(v.get(), "error", "k8s-name", what + " must be a string, found " + typeName(*v)); return; }
		std::string p = label ? labelNameProblem(v->s) : subdomainProblem(v->s);
		if (!p.empty()) add(v.get(), "error", "k8s-name", what + " \"" + v->s + "\" is invalid: " + p);
	}

	void checkLabels(const JP& labels, const std::string& where, bool values = true)
	{
		if (!labels || labels->type == NUL) return;
		if (labels->type != OBJ) { add(labels.get(), "error", "k8s-labels", where + " must be a mapping, found " + typeName(*labels)); return; }
		for (auto& kv : labels->obj.items) {
			std::string kp = qualifiedNameProblem(kv.first);
			if (!kp.empty()) add(kv.second.get(), "error", "k8s-labels", where + " key \"" + kv.first + "\" is invalid: " + kp);
			const JNode& v = *kv.second;
			if (v.type != STR) {
				add(kv.second.get(), "error", "k8s-labels", where + " value of \"" + kv.first + "\" must be a string, found " + typeName(v) +
					" (quote it, e.g. \"" + (v.type == NUL ? std::string("") : toString(v)) + "\")");
				continue;
			}
			if (values) {
				std::string vp = labelValueProblem(v.s);
				if (!vp.empty()) add(kv.second.get(), "error", "k8s-labels", where + " value \"" + v.s + "\" of \"" + kv.first + "\" is invalid: " + vp);
			}
		}
	}

	void checkAnnotations(const JP& ann)
	{
		if (!ann || ann->type == NUL) return;
		if (ann->type != OBJ) { add(ann.get(), "error", "k8s-labels", "metadata.annotations must be a mapping, found " + typeName(*ann)); return; }
		for (auto& kv : ann->obj.items) {
			std::string kp = qualifiedNameProblem(kv.first);
			if (!kp.empty()) add(kv.second.get(), "error", "k8s-labels", "annotation key \"" + kv.first + "\" is invalid: " + kp);
			if (kv.second->type != STR)
				add(kv.second.get(), "error", "k8s-labels", "annotation \"" + kv.first + "\" must be a string, found " + typeName(*kv.second) + " (quote it)");
		}
	}

	// a base64 field: valid and on one line
	void checkBase64(const JP& v, const std::string& what)
	{
		if (!v || v->type == NUL) return;
		if (v->type != STR) { add(v.get(), "error", "k8s-base64", what + " must be a base64 string, found " + typeName(*v)); return; }
		std::string joined;
		bool hasSpace = false;
		for (char c : v->s) { if (c == ' ' || c == '\t' || c == '\n' || c == '\r') hasSpace = true; else joined += c; }
		if (!isBase64(joined)) {
			add(v.get(), "error", "k8s-base64", what + " is not valid base64");
			return;
		}
		if (!hasSpace) return;
		add(v.get(), "error", "k8s-base64", what + " is wrapped across lines; Kubernetes needs base64 data on one line (fixable)");
		if (!fixes || !doc) return;
		auto sp = doc->scalars.find(v.get());
		if (sp == doc->scalars.end()) return;
		size_t s = sp->second.start, e = sp->second.end;
		std::string orig = text.substr(s, e - s);
		std::string repl = joined;
		// a block scalar's range ends after its last line break: keep one
		size_t tail = orig.size();
		while (tail > 0 && (orig[tail - 1] == '\n' || orig[tail - 1] == '\r' || orig[tail - 1] == ' ')) --tail;
		if (tail < orig.size() && orig.find('\n', tail) != std::string::npos) repl += orig.find("\r\n", tail) != std::string::npos ? "\r\n" : "\n";
		fixes->push_back({ s, e, repl, sp->second.line, what });
	}

	void checkPodSpec(const JP& spec, const std::string& where)
	{
		if (!spec || spec->type != OBJ) return;
		for (const char* list : { "containers", "initContainers", "ephemeralContainers" }) {
			JP cs = field(spec, list);
			if (!cs || cs->type != ARR) continue;
			std::set<std::string> names;
			for (auto& c : cs->arr) {
				JP n = field(c, "name");
				if (!n) { if (c->type == OBJ) add(c.get(), "error", "k8s-structure", where + "." + list + ": a container is missing required field \"name\""); continue; }
				checkName(n, where + "." + list + " name", true);
				if (n->type == STR && !names.insert(n->s).second) add(n.get(), "error", "k8s-name", "duplicate container name \"" + n->s + "\" in " + where + "." + list);
			}
		}
	}

	// templates: spec.template (Deployment...), spec.jobTemplate.spec.template (CronJob)
	void checkTemplates(const JP& root)
	{
		JP spec = field(root, "spec");
		if (!spec) return;
		auto tmpl = [&](const JP& t, const std::string& where) {
			if (!t || t->type != OBJ) return;
			JP md = field(t, "metadata");
			if (opt.labels && md) { checkLabels(field(md, "labels"), where + ".metadata.labels"); checkAnnotations(field(md, "annotations")); }
			if (opt.names) checkPodSpec(field(t, "spec"), where + ".spec");
		};
		tmpl(field(spec, "template"), "spec.template");
		JP jt = field(spec, "jobTemplate");
		if (jt) tmpl(field(field(jt, "spec"), "template"), "spec.jobTemplate.spec.template");
		if (opt.labels) {
			JP sel = field(spec, "selector");
			if (sel && sel->type == OBJ) {
				JP ml = field(sel, "matchLabels");
				if (ml) checkLabels(ml, "spec.selector.matchLabels");
				else if (std::string(field(root, "kind") && field(root, "kind")->type == STR ? field(root, "kind")->s : "") == "Service")
					checkLabels(sel, "spec.selector");
			}
		}
	}

	void checkResource(const JP& root, const std::string& prefix)
	{
		if (!root || root->type == NUL) return;
		if (root->type != OBJ) {
			add(root.get(), "error", "k8s-structure", prefix + "a Kubernetes resource must be a mapping, found " + typeName(*root));
			return;
		}
		JP api = field(root, "apiVersion"), kind = field(root, "kind"), md = field(root, "metadata");
		bool ok = true;
		if (!api) { add(root.get(), "error", "k8s-structure", prefix + "missing required field \"apiVersion\""); ok = false; }
		else if (api->type != STR) { add(api.get(), "error", "k8s-structure", prefix + "apiVersion must be a string, found " + typeName(*api)); ok = false; }
		if (!kind) { add(root.get(), "error", "k8s-structure", prefix + "missing required field \"kind\""); ok = false; }
		else if (kind->type != STR) { add(kind.get(), "error", "k8s-structure", prefix + "kind must be a string, found " + typeName(*kind)); ok = false; }
		std::string k = ok ? kind->s : "";
		// kind: List (kubectl get -o yaml)
		if (ok && k.size() >= 4 && k.compare(k.size() - 4, 4, "List") == 0 && field(root, "items")) {
			JP items = field(root, "items");
			if (items->type == ARR)
				for (size_t i = 0; i < items->arr.size(); ++i) checkResource(items->arr[i], prefix + "items[" + std::to_string(i) + "]: ");
			return;
		}
		if (!md) add(root.get(), "error", "k8s-structure", prefix + "missing required field \"metadata\"");
		else if (md->type != OBJ) add(md.get(), "error", "k8s-structure", prefix + "metadata must be a mapping, found " + typeName(*md));
		else {
			JP name = field(md, "name"), gen = field(md, "generateName"), ns = field(md, "namespace");
			if (!name && !gen) add(md.get(), "error", "k8s-structure", prefix + "missing required field \"metadata.name\"");
			if (opt.names) {
				bool labelRule = k == "Namespace" || k == "Service";
				checkName(name, prefix + "metadata.name", labelRule);
				checkName(ns, prefix + "metadata.namespace", true);
			}
			if (opt.labels) { checkLabels(field(md, "labels"), prefix + "metadata.labels"); checkAnnotations(field(md, "annotations")); }
			if (opt.duplicates && ok && name && name->type == STR) {
				std::string group = api->s.find('/') == std::string::npos ? "" : api->s.substr(0, api->s.find('/'));
				std::string key = group + "|" + k + "|" + (ns && ns->type == STR ? ns->s : "") + "|" + name->s;
				auto it = resources.find(key);
				int line = li.lineOf((size_t)name->position);
				if (it != resources.end())
					add(name.get(), "error", "k8s-duplicate", prefix + "duplicate resource: " + k + " \"" + name->s + "\" is already defined in document " +
						std::to_string(it->second.doc) + " (line " + std::to_string(it->second.line) + ")");
				else resources[key] = { doc ? doc->index : 0, line };
			}
		}
		if (!ok) return;
		if (opt.labels || opt.names) checkTemplates(root);
		if (k == "Pod" && opt.names) checkPodSpec(field(root, "spec"), "spec");
		if (opt.base64) {
			if (k == "Secret") {
				JP data = field(root, "data");
				if (data && data->type == OBJ) for (auto& kv : data->obj.items) checkBase64(kv.second, "Secret data \"" + kv.first + "\"");
				JP sd = field(root, "stringData");
				if (sd && sd->type == OBJ)
					for (auto& kv : sd->obj.items)
						if (kv.second->type != STR) add(kv.second.get(), "error", "k8s-base64", "Secret stringData \"" + kv.first + "\" must be a string, found " + typeName(*kv.second));
			}
			if (k == "ConfigMap") {
				JP bd = field(root, "binaryData");
				if (bd && bd->type == OBJ) for (auto& kv : bd->obj.items) checkBase64(kv.second, "ConfigMap binaryData \"" + kv.first + "\"");
				JP data = field(root, "data");
				if (data && data->type == OBJ)
					for (auto& kv : data->obj.items)
						if (kv.second->type != STR) add(kv.second.get(), "error", "k8s-structure", "ConfigMap data \"" + kv.first + "\" must be a string, found " + typeName(*kv.second) + " (quote it)");
			}
			findBase64Fields(root);
		}
		if (opt.schemas && schemas) validateSchema(root, api->s, k, prefix);
	}

	// caBundle anywhere; kubeconfig-style *-data fields
	void findBase64Fields(const JP& n)
	{
		if (n->type == OBJ) {
			for (auto& kv : n->obj.items) {
				const std::string& key = kv.first;
				if (key == "caBundle" || key == "certificate-authority-data" || key == "client-certificate-data" || key == "client-key-data")
					checkBase64(kv.second, "\"" + key + "\"");
				else if (kv.second->isIterable()) findBase64Fields(kv.second);
			}
		}
		else if (n->type == ARR) for (auto& c : n->arr) findBase64Fields(c);
	}

	void validateSchema(const JP& root, const std::string& apiVersion, const std::string& kind, const std::string& prefix)
	{
		std::string source;
		bool netErr = false;
		JP schema = schemas->get(apiVersion, kind, source, netErr);
		if (!schema) {
			if (netErr) {
				if (!reportedNetwork) add(root.get(), "warning", "schema", source);
				reportedNetwork = true;
			}
			else if (reportedMissingSchema.insert(apiVersion + " " + kind).second)
				add(root.get(), "info", "schema", prefix + "no schema found for " + apiVersion + " " + kind + " (" + source + "); not schema-validated");
			return;
		}
		std::vector<SchemaError> errs;
		try {
			SchemaValidator v(schema);
			v.validate(root, errs, 200);
		}
		catch (const std::exception& e) {
			add(root.get(), "warning", "schema", prefix + "the schema for " + kind + " could not be used: " + e.what());
			return;
		}
		std::set<size_t> reportedAt;   // positions that already have a problem (from these checks or the schema)
		for (auto& q : out) if (q.doc == (doc ? doc->index : 0)) reportedAt.insert(q.pos);
		for (size_t i = 0; i < errs.size(); ++i) {
			const SchemaError& e = errs[i];
			bool addl = e.message.rfind("Key \"", 0) == 0 && e.message.find("didn't match additionalProperties schema") != std::string::npos;
			// one message per problem: the "didn't match additionalProperties" summary only when it is the only one
			if (reportedAt.count((size_t)e.pos)) continue;
			reportedAt.insert((size_t)e.pos);
			std::string msg = e.message;
			if (addl) {
				std::string key = e.message.substr(5, e.message.find('"', 5) - 5);
				msg = "unknown field \"" + key + "\" (not in the schema for " + kind + "; misspelt, or wrongly indented?)";
			}
			Problem p;
			p.doc = doc ? doc->index : 0;
			p.pos = (size_t)e.pos;
			p.line = li.lineOf(p.pos);
			p.col = li.colOf(p.pos);
			p.level = "error";
			p.rule = "schema";
			p.message = prefix + (e.path.empty() ? "" : e.path + ": ") + msg;
			out.push_back(p);
		}
	}
};

std::string expandHome(const std::string& p)
{
	if (!p.empty() && p[0] == '~') return std::string(g_get_home_dir()) + p.substr(1);
	return p;
}

}  // namespace

// ---------------------------------------------------------------- SchemaStore
std::string SchemaStore::fetch(const std::string& url, const std::string& file, bool& notFound, bool& netError)
{
	notFound = netError = false;
	gchar* contents = nullptr;
	gsize n = 0;
	if (g_file_get_contents(file.c_str(), &contents, &n, nullptr)) {
		std::string s(contents, n);
		g_free(contents);
		return s;
	}
	if (g_file_test((file + ".missing").c_str(), G_FILE_TEST_EXISTS)) { notFound = true; return ""; }
	if (!download) { notFound = true; return ""; }
	gchar* dir = g_path_get_dirname(file.c_str());
	g_mkdir_with_parents(dir, 0755);
	g_free(dir);
	std::string tmp = file + ".part";
	const gchar* argv[] = { "curl", "-fsSL", "--max-time", "30", "-o", tmp.c_str(), url.c_str(), nullptr };
	gint status = 0;
	GError* err = nullptr;
	bool ran = g_spawn_sync(nullptr, const_cast<gchar**>(argv), nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr, &status, &err);
	if (!ran) {
		if (err) g_error_free(err);
		netError = true;
		return "";
	}
	int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
	if (code == 22) {   // HTTP error (404): there is no such schema; remember that
		g_unlink(tmp.c_str());
		g_file_set_contents((file + ".missing").c_str(), url.c_str(), -1, nullptr);
		notFound = true;
		return "";
	}
	if (code != 0) { g_unlink(tmp.c_str()); netError = true; return ""; }
	g_rename(tmp.c_str(), file.c_str());
	if (g_file_get_contents(file.c_str(), &contents, &n, nullptr)) {
		std::string s(contents, n);
		g_free(contents);
		return s;
	}
	netError = true;
	return "";
}

JP SchemaStore::get(const std::string& apiVersion, const std::string& kind, std::string& source, bool& networkError)
{
	networkError = false;
	std::string group, ver = apiVersion;
	size_t slash = apiVersion.find('/');
	if (slash != std::string::npos) { group = apiVersion.substr(0, slash); ver = apiVersion.substr(slash + 1); }
	gchar* lk = g_ascii_strdown(kind.c_str(), -1);
	std::string lkind = lk;
	g_free(lk);
	static const std::set<std::string> builtinGroups = { "", "apps", "batch", "autoscaling", "policy", "extensions" };
	bool builtin = builtinGroups.count(group) || (group.size() > 7 && group.compare(group.size() - 7, 7, ".k8s.io") == 0);
	std::string root = expandHome(cacheDir.empty() ? (g_getenv("NPP_HOME") && *g_getenv("NPP_HOME") ? std::string(g_getenv("NPP_HOME")) : std::string(g_get_home_dir()) + "/.notepadpp-linux") + "/cache/yaml-tools/schemas" : cacheDir);
	std::vector<std::pair<std::string, std::string>> tries;   // url, cache file
	if (builtin) {
		std::string dir = (k8sVersion.empty() ? "master" : k8sVersion) + "-standalone" + (strict ? "-strict" : "");
		std::string file = lkind + (group.empty() ? "" : "-" + group.substr(0, group.find('.'))) + "-" + ver + ".json";
		tries.push_back({ "https://raw.githubusercontent.com/yannh/kubernetes-json-schema/master/" + dir + "/" + file, root + "/" + dir + "/" + file });
	}
	if (crdCatalog && !group.empty()) {
		std::string file = lkind + "_" + ver + ".json";
		tries.push_back({ "https://raw.githubusercontent.com/datreeio/CRDs-catalog/main/" + group + "/" + file, root + "/crds/" + group + "/" + file });
	}
	for (auto& t : tries) {
		auto m = mem_.find(t.second);
		if (m != mem_.end()) { source = t.first; return m->second; }
		if (missing_.count(t.second)) continue;
		bool notFound, net;
		std::string body = fetch(t.first, t.second, notFound, net);
		if (net) {
			networkError = true;
			source = "could not download the schema " + t.first + " (no network, or curl is not installed?); schema validation was skipped. "
			         "Turn off downloads in YAML Tools > Settings to validate without schemas.";
			return nullptr;
		}
		if (notFound) { missing_.insert(t.second); continue; }
		ParserOptions po;
		po.loggerLevel = Severity::FATAL;
		ParseResult pr = parseJson(body, po);
		if (pr.fatal) { missing_.insert(t.second); continue; }
		mem_[t.second] = pr.json;
		source = t.first;
		return pr.json;
	}
	source = download ? (builtin ? "not in the Kubernetes " + (k8sVersion.empty() ? std::string("master") : k8sVersion) + " schemas" : "a custom resource not in the CRDs catalog")
	                  : "schema downloads are off and it is not in the cache";
	return nullptr;
}

void SchemaStore::clearCache()
{
	mem_.clear();
	missing_.clear();
	std::string root = expandHome(cacheDir.empty() ? (g_getenv("NPP_HOME") && *g_getenv("NPP_HOME") ? std::string(g_getenv("NPP_HOME")) : std::string(g_get_home_dir()) + "/.notepadpp-linux") + "/cache/yaml-tools/schemas" : cacheDir);
	// remove the cached files (two or three levels: <dir>/<file>, crds/<group>/<file>)
	std::function<void(const std::string&)> rm = [&](const std::string& d) {
		GDir* dir = g_dir_open(d.c_str(), 0, nullptr);
		if (!dir) return;
		const gchar* name;
		while ((name = g_dir_read_name(dir))) {
			std::string p = d + "/" + name;
			if (g_file_test(p.c_str(), G_FILE_TEST_IS_DIR)) { rm(p); g_rmdir(p.c_str()); }
			else g_unlink(p.c_str());
		}
		g_dir_close(dir);
	};
	rm(root);
}

// ---------------------------------------------------------------- entry points
std::vector<Problem> checkKubernetes(const std::string& text, const YamlStream& stream, const K8sOptions& opt,
	SchemaStore* schemas, std::vector<Fix>* fixes)
{
	Checker c(text, opt, schemas, fixes);
	for (auto& d : stream.docs) {
		c.doc = &d;
		c.checkResource(d.root, "");
	}
	std::stable_sort(c.out.begin(), c.out.end(), [](const Problem& a, const Problem& b) {
		return a.line != b.line ? a.line < b.line : a.col < b.col;
	});
	return c.out;
}

std::string applyFixes(const std::string& text, std::vector<Fix> fixes)
{
	std::sort(fixes.begin(), fixes.end(), [](const Fix& a, const Fix& b) { return a.start > b.start; });
	std::string out = text;
	size_t lastStart = std::string::npos;
	for (auto& f : fixes) {
		if (f.end > lastStart || f.end > out.size()) continue;   // overlapping: skip
		out.replace(f.start, f.end - f.start, f.replacement);
		lastStart = f.start;
	}
	return out;
}

}  // namespace yt
