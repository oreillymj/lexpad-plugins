// JsonTools for Notepad++ for Linux: JSON to CSV (reimplements JsonTools' JsonTabularizer and
// the parts of JsonSchemaMaker it relies on, Apache-2.0): the default / full-recursive /
// no-recursion / stringify-iterables strategies and RFC 4180 CSV output.
#pragma once

#include "jnode.h"
#include <string>
#include <vector>

namespace jt {

enum class TabStrategy { Default, FullRecursive, NoRecursion, StringifyIterables };

// Builds an array of records (objects) from `json`; throws std::runtime_error when the JSON
// does not have a shape that can be made into a table.
JP buildTable(const JP& json, TabStrategy strategy, const std::string& keySep = ".");

// CSV text of an array of records. The header is `header` if given, else every key in the
// table, sorted; or, with useFirstRowKeysAsHeader, the first row's keys followed by the
// (sorted) remaining keys.
std::string tableToCsv(const JP& table, char delim = ',', char quote = '"', const std::string& eol = "\n",
	bool boolsAsInts = false, bool useFirstRowKeysAsHeader = false, const std::vector<std::string>* header = nullptr);

// RFC 4180 helpers
void csvAppendQuoted(std::string& out, const std::string& s, char delim, char quote);
void csvAppendValue(std::string& out, const JNode& n, char delim, char quote, bool boolsAsInts);

}  // namespace jt
