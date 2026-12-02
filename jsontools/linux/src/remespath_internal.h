// JsonTools for Notepad++ for Linux: RemesPath internals shared by the parser/evaluator
// (remespath.cpp) and the function library (remespath_functions.cpp).
#pragma once

#include "remespath.h"
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace jt {
namespace rp {

struct Expr;
using EP = std::shared_ptr<Expr>;

enum class EK { Lit, Cur, Var, Unop, Binop, Func, Indexed, FStr, Slice };

struct Indexer {
	enum Kind { List, Star, RecStar, ObjProj, ArrProj, Map } kind = List;
	bool recursive = false, negated = false, fromDot = false;
	std::vector<EP> items;               // List: keys / indices / slices / boolean index; projections: values
	std::vector<std::string> keys;       // ObjProj keys
	EP expr;                             // Map
};

struct FuncDef;

struct Expr {
	EK kind = EK::Lit;
	JP lit;
	std::string name;                    // Var name, Unop/Binop operator
	EP a, b;                             // operands; Indexed: a = base
	const FuncDef* fn = nullptr;
	std::vector<EP> args;                // Func arguments (nullptr = omitted optional argument); FStr parts; Slice parts
	bool spreadLast = false;
	std::vector<Indexer> idx;
	std::vector<std::string> fstrLits;   // FStr: literal text before each interpolated part (+1 trailing)
};

struct Ctx {
	JP root;
	std::map<std::string, JP> vars;
	int64_t loopCounter = -1;            // for loop() inside s_sub callbacks (-1 elsewhere)
};

// an argument as seen by a function: a value, or (for "function" arguments that reference @)
// an expression to evaluate on demand; then v holds the @ of the call
struct Arg {
	JP v;
	const Expr* fn = nullptr;
	Ctx* ctx = nullptr;
	JP call(const JP& cur) const;        // evaluate fn with @ = cur (or return v)
	JP force() const { return fn ? call(v) : v; }   // evaluate fn with the call's @
	bool isFn() const { return fn != nullptr; }
};

using FnImpl = std::function<JP(std::vector<Arg>& args, Ctx& ctx)>;

struct FuncDef {
	std::string name;
	int minArgs, maxArgs;                // maxArgs -1 = unlimited
	bool vectorized;                     // applied to each element of an iterable first argument
	unsigned lambdaArgs;                 // bitmask: arguments passed as functions of each element
	bool lazy;                           // arguments evaluated on demand (and/or)
	FnImpl impl;
};

const FuncDef* findFunction(const std::string& name);
JP evalExpr(const Expr& e, const JP& cur, Ctx& ctx);
bool dependsOnInput(const Expr& e);

// helpers shared with the functions
[[noreturn]] void fail(const std::string& msg);
int64_t toInt(const JNode& n, const char* what);
double toNum(const JNode& n, const char* what);
const std::string& toStr(const JNode& n, const char* what);
std::shared_ptr<Regex> toRegex(const JNode& n, bool stringIsLiteral);
std::vector<size_t> sliceIndices(const JNode& slice, size_t len);
std::string compactRepr(const JNode& n);   // Python-style compact representation (s_cat, f-strings)
size_t utf16Len(const std::string& s);

}  // namespace rp
}  // namespace jt
