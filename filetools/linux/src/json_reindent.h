#pragma once
#include <string>

// Notepad++ for Linux addition to Datamodder File Tools: re-indents JSON (and JSONC / JSON5-ish
// text) without re-serialising it. Every token is kept exactly as written - strings, numbers,
// comments, key order - and only the whitespace between tokens is rewritten: one member per
// line, `indent` spaces per level, ": " after keys, empty {} and [] kept together, comments
// kept on their own line or after the token they followed. Text that isn't valid JSON is
// re-indented as far as its brackets go; nothing is lost. CRLF files stay CRLF.
std::string json_reindent(const std::string& src, int indent);
