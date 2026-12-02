// JsonTools for Notepad++ for Linux: JSON node model.
// A C++ reimplementation of JsonTools' JNode/JArray/JObject (molsonkiko/JsonToolsNppPlugin,
// Apache-2.0): the same types, equality and ordering rules, and the same text formats
// (compact, minimal-whitespace, Google/Whitesmith/PPrint pretty-printing).
// Nodes are shared (JP = shared_ptr) so that query results refer to the nodes of the parsed
// document: RemesPath assignment expressions mutate them in place, and the tree view can map
// them back to their position (byte offset) in the document.
#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

typedef struct _GRegex GRegex;

namespace jt {

enum Dtype : uint32_t {
	BOOL = 1, INT = 2, FLOAT = 4, STR = 8, NUL = 16, ARR = 32, OBJ = 64, UNKNOWN = 128,
	SLICE = 256, REGEX = 1024,
	NUM = INT | FLOAT,
	ITERABLE = ARR | OBJ,
	SCALAR = BOOL | INT | FLOAT | STR | NUL,
	ANYTHING = SCALAR | ITERABLE | REGEX | SLICE,
	STR_OR_REGEX = STR | REGEX,
	INT_OR_SLICE = INT | SLICE,
	INT_OR_BOOL = INT | BOOL,
	NUM_OR_BOOL = NUM | BOOL,
	ARR_OR_OBJ = ARR | OBJ,
};
inline Dtype operator|(Dtype a, Dtype b) { return Dtype((uint32_t)a | (uint32_t)b); }

std::string dtypeName(Dtype t);   // "integer", "number", "string"... (JSON Schema names)

struct JNode;
using JP = std::shared_ptr<JNode>;

// A compiled regular expression (GLib GRegex = PCRE2, Perl syntax like .NET's)
struct Regex {
	std::string pattern;
	GRegex* re = nullptr;
	explicit Regex(const std::string& pat, bool ignoreCase = false);
	~Regex();
	Regex(const Regex&) = delete;
	Regex& operator=(const Regex&) = delete;
	bool isMatch(const std::string& s) const;
	bool search(const std::string& s, size_t& start, size_t& end, size_t from = 0) const;
	// all matches: each one as the list of group strings (group 0 = whole match); -1 offsets for unset groups
	std::vector<std::vector<std::pair<int, int>>> findAll(const std::string& s) const;
	int groupCount() const;
};

// Ordered object storage (insertion order preserved, like .NET's Dictionary in practice)
struct ObjMap {
	std::vector<std::pair<std::string, JP>> items;
	std::unordered_map<std::string, size_t> index;
	size_t size() const { return items.size(); }
	bool has(const std::string& k) const { return index.count(k) != 0; }
	JP get(const std::string& k) const { auto it = index.find(k); return it == index.end() ? nullptr : items[it->second].second; }
	void set(const std::string& k, JP v);
	bool remove(const std::string& k);
	void clear() { items.clear(); index.clear(); }
};

struct JNode {
	Dtype type = NUL;
	bool b = false;
	int64_t i = 0;
	double d = 0;
	std::string s;
	std::vector<JP> arr;
	ObjMap obj;
	std::shared_ptr<Regex> regex;
	// slicer [start:stop:step]; unset parts are "has*" false
	int sl[3] = {0, 0, 0};
	bool slHas[3] = {false, false, false};
	int nslice = 0;
	int64_t position = 0;   // byte offset of the node in the parsed text

	JNode() = default;
	bool isNum() const { return type == INT || type == FLOAT; }
	bool isIterable() const { return type == ARR || type == OBJ; }
	double asDouble() const;   // INT/FLOAT/BOOL
	size_t length() const { return type == ARR ? arr.size() : type == OBJ ? obj.size() : 0; }
};

// constructors
JP mkNull(int64_t pos = 0);
JP mkBool(bool v, int64_t pos = 0);
JP mkInt(int64_t v, int64_t pos = 0);
JP mkFloat(double v, int64_t pos = 0);
JP mkStr(const std::string& v, int64_t pos = 0);
JP mkArr(int64_t pos = 0);
JP mkArr(std::vector<JP> items, int64_t pos = 0);
JP mkObj(int64_t pos = 0);
JP mkRegex(const std::string& pattern);
JP copyNode(const JP& n);   // deep copy
// make `dst` have the scalar value of `src` (used for in-place mutation)
void assignScalar(JNode& dst, const JNode& src);

// comparison: numbers (and booleans) compare numerically; strings ordinally; null == null.
// Throws std::invalid_argument for incomparable types (as upstream's CompareTo does).
int compare(const JNode& a, const JNode& b);
bool equals(const JNode& a, const JNode& b);   // deep; throws for array-vs-non-array etc.
bool tryEquals(const JNode& a, const JNode& b);
bool truthy(const JNode& n);

// formatting
std::string doubleToString(double d);         // .NET "R" style, with ".0" for integral values
std::string strToString(const std::string& s, bool quoted);   // JSON string escaping
enum class PrintStyle { Minimal, Compact, Google, Whitesmith, PPrint };
struct FormatOptions {
	PrintStyle style = PrintStyle::Google;
	bool sortKeys = true;
	int indent = 4;
	bool useTabs = false;
	std::string eol = "\n";
	int maxPPrintLine = 80;   // PPrint: wrap arrays/objects longer than this
};
std::string toString(const JNode& n, bool sortKeys = true, const char* kvSep = ": ", const char* itemSep = ", ");
std::string format(const JNode& n, const FormatOptions& o);
// The "value or ToString": a string node's raw value, anything else's compact representation
std::string valueOrToString(const JNode& n);

struct RemesPathException : std::runtime_error {
	using std::runtime_error::runtime_error;
};

}  // namespace jt
