// JsonTools for Notepad++ for Linux: RemesPath query language.
// A C++ reimplementation of JsonTools' RemesPath (molsonkiko/JsonToolsNppPlugin, Apache-2.0),
// following its documentation (docs/RemesPath.md) and checked against its unit tests: indexing,
// slicing, recursive search, boolean indexing, vectorized arithmetic, projections, f-strings,
// assignment (mutation), variables, for loops and the function library.
#pragma once

#include "jnode.h"
#include <string>

namespace jt {

// Runs `query` on `input`. Assignment expressions mutate `input` in place.
// Throws RemesPathException (or std::exception) on errors.
JP remesSearch(const std::string& query, const JP& input);

// true if the query contains an assignment (so it would modify the document)
bool remesIsMutation(const std::string& query);

// the RemesPath path of `target` within `root` (e.g. ".foo[2][`a b`]"), or "" if not found.
// style: 0 = RemesPath, 1 = Python ['foo'][2], 2 = JavaScript .foo[2]
std::string pathTo(const JP& root, const JNode* target, int style = 0);
std::string formatKey(const std::string& key, int style);

}  // namespace jt
