// Notepad++ for Linux: JSON re-indent for Datamodder File Tools (see json_reindent.h).
#include "json_reindent.h"
#include <vector>

namespace {

enum class T { Open, Close, Comma, Colon, Atom, LineComment, BlockComment };

struct Tok {
	T type;
	std::string text;
	bool newlineBefore;   // the source had a line break between the previous token and this one
};

std::vector<Tok> tokenize(const std::string& s)
{
	std::vector<Tok> toks;
	size_t i = 0, n = s.size();
	bool nl = false;
	while (i < n) {
		char c = s[i];
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { if (c == '\n') nl = true; ++i; continue; }
		Tok t{ T::Atom, "", nl };
		nl = false;
		size_t start = i;
		if (c == '{' || c == '[') { t.type = T::Open; ++i; }
		else if (c == '}' || c == ']') { t.type = T::Close; ++i; }
		else if (c == ',') { t.type = T::Comma; ++i; }
		else if (c == ':') { t.type = T::Colon; ++i; }
		else if (c == '/' && i + 1 < n && s[i + 1] == '/') {
			t.type = T::LineComment;
			while (i < n && s[i] != '\n' && s[i] != '\r') ++i;
		}
		else if (c == '/' && i + 1 < n && s[i + 1] == '*') {
			t.type = T::BlockComment;
			size_t e = s.find("*/", i + 2);
			i = e == std::string::npos ? n : e + 2;
		}
		else if (c == '#') {   // Python-style comment (not JSON, but keep it)
			t.type = T::LineComment;
			while (i < n && s[i] != '\n' && s[i] != '\r') ++i;
		}
		else if (c == '"' || c == '\'') {
			++i;
			while (i < n && s[i] != c) {
				if (s[i] == '\\' && i + 1 < n) ++i;
				else if (s[i] == '\n') break;   // unterminated: stop at the line end
				++i;
			}
			if (i < n && s[i] == c) ++i;
		}
		else {
			// a number, literal, unquoted key... up to the next structural character
			while (i < n) {
				char d = s[i];
				if (d == ' ' || d == '\t' || d == '\r' || d == '\n' || d == '{' || d == '}' || d == '[' || d == ']' ||
				    d == ',' || d == ':' || d == '"' || d == '\'') break;
				if (d == '/' && i + 1 < n && (s[i + 1] == '/' || s[i + 1] == '*')) break;
				++i;
			}
			if (i == start) ++i;
		}
		t.text = s.substr(start, i - start);
		toks.push_back(t);
	}
	return toks;
}

}  // namespace

std::string json_reindent(const std::string& src, int indent)
{
	if (indent < 0) indent = 2;
	const bool crlf = src.find("\r\n") != std::string::npos;
	std::vector<Tok> toks = tokenize(src);
	std::string out;
	int depth = 0;
	bool lineStart = true;   // nothing written on the current line yet
	auto newline = [&]() {
		while (!out.empty() && out.back() == ' ') out.pop_back();
		if (!out.empty()) out += '\n';
		lineStart = true;
	};
	auto pad = [&]() {
		if (lineStart) { out.append((size_t)(indent * (depth > 0 ? depth : 0)), ' '); lineStart = false; }
	};
	auto nextSignificant = [&](size_t k) {
		while (k < toks.size() && (toks[k].type == T::LineComment || toks[k].type == T::BlockComment)) ++k;
		return k;
	};
	for (size_t k = 0; k < toks.size(); ++k) {
		const Tok& t = toks[k];
		switch (t.type) {
			case T::Open: {
				pad();
				out += t.text;
				size_t nx = nextSignificant(k + 1);
				if (nx == k + 1 && nx < toks.size() && toks[nx].type == T::Close) {
					out += toks[nx].text;   // {} and [] stay together
					k = nx;
					break;
				}
				++depth;
				newline();
				break;
			}
			case T::Close:
				--depth;
				if (!lineStart) newline();
				pad();
				out += t.text;
				break;
			case T::Comma:
				out += ',';
				// a comment that followed the comma on the same line stays there
				if (k + 1 < toks.size() && (toks[k + 1].type == T::LineComment || toks[k + 1].type == T::BlockComment) && !toks[k + 1].newlineBefore) break;
				newline();
				break;
			case T::Colon:
				out += ": ";
				break;
			case T::LineComment:
			case T::BlockComment: {
				bool sameLine = !t.newlineBefore && !lineStart && k > 0;
				if (sameLine) { if (out.back() != ' ') out += ' '; }
				else { if (!lineStart) newline(); pad(); }
				out += t.text;
				bool afterComma = sameLine && toks[k - 1].type == T::Comma;   // the comma's line break comes after it
				if (t.type == T::LineComment || afterComma || t.newlineBefore || (k + 1 < toks.size() && toks[k + 1].newlineBefore)) newline();
				else out += ' ';
				break;
			}
			case T::Atom: {
				// two values with no comma between them (invalid JSON): keep them on separate lines
				if (!lineStart && k > 0 && (toks[k - 1].type == T::Atom || toks[k - 1].type == T::Close)) newline();
				pad();
				out += t.text;
				break;
			}
		}
	}
	while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
	if (!out.empty()) out += '\n';
	if (crlf) {
		std::string tmp;
		for (char c : out) { if (c == '\n') tmp += '\r'; tmp += c; }
		out.swap(tmp);
	}
	return out;
}
