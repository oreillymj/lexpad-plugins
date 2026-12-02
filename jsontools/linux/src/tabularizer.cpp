// JsonTools for Notepad++ for Linux: JSON to CSV (see tabularizer.h).
#include "tabularizer.h"
#include <glib.h>
#include <algorithm>
#include <map>
#include <stdexcept>
#include <unordered_set>

namespace jt {

namespace {

// ---------------------------------------------------------------- minimal schema (JsonSchemaMaker)
struct Schema;
using SP = std::shared_ptr<Schema>;

struct Schema {
	bool empty = true;          // {} (nothing known yet)
	bool hasType = false;       // false = an "anyOf" schema
	uint32_t type = 0;
	SP items;                   // arrays
	std::vector<std::pair<std::string, SP>> props;   // objects (ordered)
	bool hasProps = false;
	std::vector<SP> anyOf;
	SP prop(const std::string& k) const { for (auto& p : props) if (p.first == k) return p.second; return nullptr; }
};

SP typed(uint32_t t)
{
	auto s = std::make_shared<Schema>();
	s->empty = false;
	s->hasType = true;
	s->type = t;
	return s;
}

uint32_t dtypeUnion(uint32_t a, uint32_t b)
{
	uint32_t t = a | b;
	if ((t & NUM) == NUM) t ^= INT;   // "number" is a supertype of "integer"
	return t;
}

const uint32_t ARROBJ = ARR | OBJ;

SP mergeSchemas(const SP& s1, const SP& s2);

std::vector<SP> compactAnyOf(const std::vector<SP>& anyOf)
{
	SP objs = std::make_shared<Schema>(), arrs = std::make_shared<Schema>();
	uint32_t scal = 0;
	for (auto& s : anyOf) {
		if (!s->hasType) continue;
		if (s->type & SCALAR) scal = dtypeUnion(scal, s->type);
		else if (s->type == ARR) arrs = mergeSchemas(arrs, s);
		else if (s->type == OBJ) objs = mergeSchemas(objs, s);
	}
	std::vector<SP> r;
	if (scal) r.push_back(typed(scal));
	if (!arrs->empty) r.push_back(arrs);
	if (!objs->empty) r.push_back(objs);
	return r;
}

SP mkAnyOf(std::vector<SP> v)
{
	auto s = std::make_shared<Schema>();
	s->empty = false;
	s->anyOf = std::move(v);
	return s;
}

SP mergeSchemas(const SP& s1, const SP& s2)
{
	if (s1->empty) return s2;
	if (s2->empty) return s1;
	std::vector<SP> anyof;
	uint32_t scal = 0;
	auto absorb = [&](const SP& s) {
		for (auto& v : s->anyOf) {
			if (v->hasType && (v->type & SCALAR)) scal = dtypeUnion(scal, v->type);
			else anyof.push_back(v);
		}
	};
	if (!s1->hasType) {
		absorb(s1);
		if (!s2->hasType) absorb(s2);
		else if (!(s2->type & ARROBJ)) scal = dtypeUnion(scal, s2->type);
		else anyof.push_back(s2);
		if (scal) anyof.push_back(typed(scal));
		return mkAnyOf(compactAnyOf(anyof));
	}
	if (!s2->hasType) {
		absorb(s2);
		if (!(s1->type & ARROBJ)) scal = dtypeUnion(scal, s1->type);
		else anyof.push_back(s1);
		if (scal) anyof.push_back(typed(scal));
		return mkAnyOf(compactAnyOf(anyof));
	}
	if (!(s1->type & ARROBJ)) {
		if (s1->type == 0) return s2;
		if (!(s2->type & ARROBJ)) return typed(dtypeUnion(s1->type, s2->type));
		return mkAnyOf({ typed(s1->type), s2 });
	}
	if (!(s2->type & ARROBJ)) {
		if (s2->type == 0) return s1;
		return mkAnyOf({ typed(s2->type), s1 });
	}
	if (s1->type == ARR && s2->type == ARR) {
		SP r = typed(ARR);
		if (!s1->items) r->items = s2->items;
		else if (!s2->items) r->items = s1->items;
		else r->items = mergeSchemas(s1->items, s2->items);
		return r;
	}
	if (s1->type == OBJ && s2->type == OBJ) {
		SP r = typed(OBJ);
		if (!s1->hasProps) { if (s2->hasProps) { r->props = s2->props; r->hasProps = true; } return r; }
		if (!s2->hasProps) { r->props = s1->props; r->hasProps = true; return r; }
		r->hasProps = true;
		// shared keys first (merged), then keys only in s1, then keys only in s2
		for (auto& p : s1->props) if (SP o = s2->prop(p.first)) r->props.push_back({ p.first, mergeSchemas(p.second, o) });
		for (auto& p : s1->props) if (!s2->prop(p.first)) r->props.push_back(p);
		for (auto& p : s2->props) if (!s1->prop(p.first)) r->props.push_back(p);
		return r;
	}
	return mkAnyOf({ s1, s2 });
}

SP buildSchema(const JNode& json)
{
	SP s = typed(json.type);
	if (json.type == ARR) {
		auto items = std::make_shared<Schema>();
		uint32_t scal = 0;
		for (auto& e : json.arr) {
			if (e->type & SCALAR) scal = dtypeUnion(scal, e->type);
			else items = mergeSchemas(items, buildSchema(*e));
		}
		if (scal) items = mergeSchemas(typed(scal), items);
		if (!items->empty) s->items = items;
	}
	else if (json.type == OBJ) {
		for (auto& kv : json.obj.items) s->props.push_back({ kv.first, buildSchema(*kv.second) });
		s->hasProps = !s->props.empty();
	}
	return s;
}

// ---------------------------------------------------------------- classification
enum Fmt { BAD = 1, REC = 2, ROW = 4, SCAL = 8, SQR = 16, TAB = 32, ANY_TABLE = SQR | REC | TAB };

Fmt classify(const Schema& s)
{
	if (!s.hasType) return BAD;
	if (s.type & SCALAR) return SCAL;
	if (s.type == ARR) {
		if (!s.items) return ROW;
		const Schema& items = *s.items;
		if (!items.hasType) return BAD;
		if (items.type & SCALAR) return ROW;
		if (items.type == ARR) {
			if (!items.items || !items.items->hasType) return BAD;
			return (items.items->type & ARROBJ) == 0 ? SQR : BAD;
		}
		if (!items.hasProps) return BAD;
		for (auto& p : items.props) {
			if (!p.second->hasType || (p.second->type & ARROBJ)) return BAD;
		}
		return REC;
	}
	if (!s.hasProps) return BAD;
	Fmt cls = ROW;
	for (auto& p : s.props) {
		const Schema& d = *p.second;
		if (!d.hasType) return BAD;
		if (d.type == OBJ) {
			for (auto& sp : d.props) if (!sp.second->hasType || (sp.second->type & ARROBJ)) return BAD;
			continue;
		}
		if (d.type != ARR) continue;
		if (!d.items) continue;
		if (!d.items->hasType || (d.items->type & ARROBJ)) return BAD;
		cls = TAB;
	}
	return cls;
}

// a path element: a key, or (isIndex) "every array index"
struct PathElt { bool isIndex; std::string key; };

void findTabs(const Schema& s, std::vector<PathElt>& path, std::vector<std::pair<std::vector<PathElt>, Fmt>>& out, std::unordered_set<std::string>& seen)
{
	Fmt cls = classify(s);
	if (cls == SCAL || cls == ROW) return;
	if (cls & ANY_TABLE) {
		std::string key;
		for (auto& e : path) key += e.isIndex ? std::string("\x01") : "\x02" + e.key;
		if (seen.insert(key).second) out.push_back({ path, cls });
		return;
	}
	if (!s.hasType) return;
	if (s.type == ARR) {
		if (!s.items) return;
		path.push_back({ true, "" });
		if (!s.items->hasType) for (auto& sub : s.items->anyOf) findTabs(*sub, path, out, seen);
		else findTabs(*s.items, path, out, seen);
		path.pop_back();
		return;
	}
	if (s.type != OBJ) return;
	for (auto& p : s.props) {
		path.push_back({ false, p.first });
		findTabs(*p.second, path, out, seen);
		path.pop_back();
	}
}

// ---------------------------------------------------------------- building
using Row = ObjMap;

std::string joinKeys(const std::vector<std::string>& keys, const std::string& sep)
{
	std::string s;
	for (size_t k = 0; k < keys.size(); ++k) { if (k) s += sep; s += keys[k]; }
	return s;
}

std::string fmtKey(const std::string& key, const std::string& superKey, const std::string& sep)
{
	return superKey.empty() ? key : superKey + sep + key;
}

JP rowToObj(const Row& r)
{
	JP o = mkObj();
	o->obj = r;
	return o;
}

Row resolveHang(const Row& hanging, const std::string& sep)
{
	Row r;
	for (auto& kv : hanging.items) {
		if (kv.second->type == OBJ) {
			for (auto& sub : kv.second->obj.items) {
				std::string nk = kv.first + sep + sub.first;
				if (r.has(nk)) throw std::runtime_error("Attempted to create hanging row with synthetic key " + nk + ", but " + nk + " was already a key");
				r.set(nk, sub.second);
			}
		}
		else r.set(kv.first, kv.second);
	}
	return r;
}

void anyTableToRecord(const JP& obj, Fmt cls, const Row& restOfRow, std::vector<JP>& result,
	const std::vector<std::string>& superKeys, const std::string& sep)
{
	std::string superKey = joinKeys(superKeys, sep);
	if (cls == REC) {
		for (auto& rec : obj->arr) {
			Row r = restOfRow;
			if (rec->type != OBJ) throw std::runtime_error("Expected an array of objects");
			for (auto& kv : rec->obj.items) r.set(fmtKey(kv.first, superKey, sep), kv.second);
			result.push_back(rowToObj(r));
		}
	}
	else if (cls == TAB) {
		std::vector<std::pair<std::string, JP>> arrs;
		Row notArr;
		size_t lenArr = 0;
		for (auto& kv : obj->obj.items) {
			if (kv.second->type == ARR) {
				arrs.push_back(kv);
				lenArr = std::max(lenArr, kv.second->arr.size());
			}
			else notArr.set(fmtKey(kv.first, superKey, sep), kv.second);
		}
		notArr = resolveHang(notArr, sep);
		if (lenArr == 0) {
			// one row with empty values for the arrays. (Upstream leaves out the values along the
			// path to the table and the column prefix here; both are kept.)
			Row r = restOfRow;
			for (auto& a : arrs) r.set(fmtKey(a.first, superKey, sep), mkStr(""));
			for (auto& kv : notArr.items) r.set(kv.first, kv.second);
			result.push_back(rowToObj(r));
			return;
		}
		for (size_t i = 0; i < lenArr; ++i) {
			Row r = restOfRow;
			for (auto& a : arrs) r.set(fmtKey(a.first, superKey, sep), i >= a.second->arr.size() ? mkStr("") : a.second->arr[i]);
			for (auto& kv : notArr.items) r.set(kv.first, kv.second);
			result.push_back(rowToObj(r));
		}
	}
	else if (cls == SQR) {
		for (auto& arr : obj->arr) {
			Row r = restOfRow;
			for (size_t i = 0; i < arr->arr.size(); ++i) r.set(fmtKey("col" + std::to_string(i + 1), superKey, sep), arr->arr[i]);
			result.push_back(rowToObj(r));
		}
	}
}

void buildDefault(const JP& json, Fmt cls, size_t depth, const std::vector<PathElt>& path, std::vector<JP>& result,
	const Row& restOfRow, std::vector<std::string>& superKeys, const std::string& sep)
{
	Row newRest = restOfRow;
	if (depth == path.size()) {
		anyTableToRecord(json, cls, newRest, result, superKeys, sep);
		return;
	}
	if (json->type == ARR) {
		for (auto& sub : json->arr) buildDefault(sub, cls, depth + 1, path, result, newRest, superKeys, sep);
		return;
	}
	if (json->type != OBJ) return;
	const std::string& newKey = path[depth].key;
	std::string superKey = joinKeys(superKeys, sep);
	for (auto& kv : json->obj.items) {
		if (kv.first == newKey) continue;
		std::string nk = fmtKey(kv.first, superKey, sep);
		if (kv.second->type == OBJ) {
			for (auto& sub : kv.second->obj.items)
				if (!sub.second->isIterable()) newRest.set(nk + sep + sub.first, sub.second);
		}
		else if (kv.second->type != ARR) newRest.set(nk, kv.second);
	}
	JP child = json->obj.get(newKey);
	if (!child) return;
	superKeys.push_back(newKey);
	buildDefault(child, cls, depth + 1, path, result, newRest, superKeys, sep);
	superKeys.pop_back();
}

void flattenRow(const JP& row, const std::string& sep, Row& rest, std::vector<std::string>& superKeys)
{
	std::string superKey = joinKeys(superKeys, sep);
	if (row->type == ARR) {
		for (size_t i = 0; i < row->arr.size(); ++i) {
			std::string col = "col" + std::to_string(i + 1);
			if (row->arr[i]->isIterable()) {
				superKeys.push_back(col);
				flattenRow(row->arr[i], sep, rest, superKeys);
				superKeys.pop_back();
			}
			else rest.set(fmtKey(col, superKey, sep), row->arr[i]);
		}
	}
	else if (row->type == OBJ) {
		for (auto& kv : row->obj.items) {
			if (kv.second->isIterable()) {
				superKeys.push_back(kv.first);
				flattenRow(kv.second, sep, rest, superKeys);
				superKeys.pop_back();
			}
			else rest.set(fmtKey(kv.first, superKey, sep), kv.second);
		}
	}
	else rest.set(superKey, row);
}

JP stringifyIfIterable(const JP& n)
{
	return n->isIterable() ? mkStr(toString(*n)) : n;
}

void buildStringify(const JP& obj, std::vector<JP>& result, const std::string& sep)
{
	if (obj->type == ARR) {
		for (auto& child : obj->arr) {
			Row r;
			if (child->type == ARR)
				for (size_t i = 0; i < child->arr.size(); ++i) r.set("col" + std::to_string(i + 1), stringifyIfIterable(child->arr[i]));
			else if (child->type == OBJ)
				for (auto& kv : child->obj.items) r.set(kv.first, stringifyIfIterable(kv.second));
			result.push_back(rowToObj(r));
		}
		return;
	}
	if (obj->type != OBJ) throw std::runtime_error("This JSON does not have a tabular format, and BuildTable doesn't know how to proceed.");
	std::vector<std::pair<std::string, JP>> arrs;
	Row notArr;
	size_t lenArr = 0;
	for (auto& kv : obj->obj.items) {
		if (kv.second->type == ARR) { arrs.push_back(kv); lenArr = std::max(lenArr, kv.second->arr.size()); }
		else notArr.set(kv.first, kv.second);
	}
	notArr = resolveHang(notArr, sep);
	for (size_t i = 0; i < lenArr; ++i) {
		Row r;
		for (auto& a : arrs) r.set(a.first, i >= a.second->arr.size() ? mkStr("") : stringifyIfIterable(a.second->arr[i]));
		for (auto& kv : notArr.items) r.set(kv.first, kv.second);
		result.push_back(rowToObj(r));
	}
}

}  // namespace

JP buildTable(const JP& json, TabStrategy strategy, const std::string& sep)
{
	std::vector<JP> result;
	std::vector<std::string> superKeys;
	if (strategy == TabStrategy::NoRecursion) {
		SP schema = buildSchema(*json);
		Fmt cls = classify(*schema);
		if (!(cls & ANY_TABLE)) throw std::runtime_error("This JSON does not have a tabular format, and BuildTable doesn't know how to proceed.");
		buildDefault(json, cls, 0, {}, result, Row(), superKeys, sep);
	}
	else if (strategy == TabStrategy::FullRecursive) {
		if (json->type != ARR) throw std::runtime_error("Full recursive strategy does not work on non-array JSON.");
		for (auto& child : json->arr) {
			Row r;
			std::vector<std::string> sk;
			flattenRow(child, sep, r, sk);
			result.push_back(rowToObj(r));
		}
	}
	else if (strategy == TabStrategy::StringifyIterables) {
		buildStringify(json, result, sep);
	}
	else {
		SP schema = buildSchema(*json);
		std::vector<std::pair<std::vector<PathElt>, Fmt>> tabs;
		std::vector<PathElt> path;
		std::unordered_set<std::string> seen;
		findTabs(*schema, path, tabs, seen);
		if (tabs.empty()) return mkArr();
		if (tabs.size() > 1)
			throw std::runtime_error("This JSON contains " + std::to_string(tabs.size()) + " possible tables, and BuildTable doesn't know how to proceed.");
		buildDefault(json, tabs[0].second, 0, tabs[0].first, result, Row(), superKeys, sep);
	}
	return mkArr(result);
}

void csvAppendQuoted(std::string& out, const std::string& s, char delim, char quote)
{
	bool need = false;
	for (char c : s) if (c == delim || c == '\r' || c == '\n' || c == quote) { need = true; break; }
	if (!need) { out += s; return; }
	out += quote;
	for (char c : s) { out += c; if (c == quote) out += quote; }
	out += quote;
}

void csvAppendValue(std::string& out, const JNode& n, char delim, char quote, bool boolsAsInts)
{
	switch (n.type) {
		case STR: csvAppendQuoted(out, n.s, delim, quote); return;
		case NUL: return;
		case BOOL: out += n.b ? (boolsAsInts ? "1" : "true") : (boolsAsInts ? "0" : "false"); return;
		default: csvAppendQuoted(out, toString(n), delim, quote); return;
	}
}

std::string tableToCsv(const JP& table, char delim, char quote, const std::string& eol, bool boolsAsInts,
	bool useFirstRowKeysAsHeader, const std::vector<std::string>* givenHeader)
{
	if (table->type != ARR) throw std::runtime_error("Expected an array of records");
	for (auto& row : table->arr)
		if (row->type != OBJ) throw std::runtime_error("Expected an array of records (objects)");
	std::vector<std::string> header;
	if (givenHeader) header = *givenHeader;
	else {
		std::unordered_set<std::string> inHeader;
		if (useFirstRowKeysAsHeader && !table->arr.empty())
			for (auto& kv : table->arr[0]->obj.items) if (inHeader.insert(kv.first).second) header.push_back(kv.first);
		size_t sortFrom = header.size();
		for (auto& row : table->arr)
			for (auto& kv : row->obj.items) if (inHeader.insert(kv.first).second) header.push_back(kv.first);
		std::sort(header.begin() + (long)sortFrom, header.end(), [](const std::string& a, const std::string& b) {
			return g_utf8_collate(a.c_str(), b.c_str()) < 0;
		});
	}
	std::string out;
	for (size_t i = 0; i < header.size(); ++i) {
		csvAppendQuoted(out, header[i], delim, quote);
		if (i + 1 < header.size()) out += delim;
	}
	out += eol;
	for (auto& row : table->arr) {
		for (size_t i = 0; i < header.size(); ++i) {
			JP v = row->obj.get(header[i]);
			if (v) csvAppendValue(out, *v, delim, quote, boolsAsInts);
			if (i + 1 < header.size()) out += delim;
		}
		out += eol;
	}
	return out;
}

}  // namespace jt
