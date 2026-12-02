/*
  This Source Code Form is subject to the terms of the Mozilla Public
  License, v. 2.0. If a copy of the MPL was not distributed with this file,
  You can obtain one at https://mozilla.org/MPL/2.0/.

  Copyright (c) 2024 Robert Di Pardo <dipardo.r@gmail.com>

  Notepad++ for Linux: replaces upstream's TextConv.cpp. The plugin treats wide strings as UTF-16
  (as wchar_t is on Windows): characters past U+FFFF are surrogate pairs, which its encoders and
  decoders handle. wchar_t is 32 bits on Linux, so the conversions here produce and read UTF-16
  code units, keeping that behaviour. Every code page is UTF-8 here (the editor's documents are).
*/
#include <algorithm>
#include <cstring>
#include <locale>
#include "TextConv.h"

// --------------------------------------------------------------------------------------
// TextConv
// --------------------------------------------------------------------------------------
void TextConv::bytesToText(const char *src, std::wstring &dest, UINT /*cp*/) {
	if (!src)
		return;
	std::wstring out;
	const unsigned char *s = reinterpret_cast<const unsigned char *>(src);
	while (*s) {
		unsigned c = *s, cp = 0xFFFD;
		int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
		if (n == 0) {
			cp = c;
			++s;
		} else if (n > 0) {
			cp = c & (0x3F >> n);
			int i = 1;
			for (; i <= n && (s[i] & 0xC0) == 0x80; ++i)
				cp = (cp << 6) | (s[i] & 0x3F);
			if (i <= n)
				cp = 0xFFFD; // truncated sequence
			s += i;
		} else {
			++s; // invalid lead byte
		}
		if (cp >= 0x10000 && cp <= 0x10FFFF) {
			cp -= 0x10000;
			out += static_cast<wchar_t>(0xD800 + (cp >> 10));
			out += static_cast<wchar_t>(0xDC00 + (cp & 0x3FF));
		} else {
			out += static_cast<wchar_t>(cp);
		}
	}
	dest = out;
}
// --------------------------------------------------------------------------------------
void TextConv::textToBytes(const wchar_t *src, std::string &dest, UINT /*cp*/) {
	if (!src)
		return;
	std::string out;
	for (const wchar_t *p = src; *p; ++p) {
		unsigned long cp = static_cast<unsigned long>(*p);
		if (cp >= 0xD800 && cp <= 0xDBFF && p[1] >= 0xDC00 && p[1] <= 0xDFFF) {
			cp = 0x10000 + ((cp - 0xD800) << 10) + (static_cast<unsigned long>(p[1]) - 0xDC00);
			++p;
		}
		if (cp < 0x80) {
			out += static_cast<char>(cp);
		} else if (cp < 0x800) {
			out += static_cast<char>(0xC0 | (cp >> 6));
			out += static_cast<char>(0x80 | (cp & 0x3F));
		} else if (cp < 0x10000) {
			out += static_cast<char>(0xE0 | (cp >> 12));
			out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
			out += static_cast<char>(0x80 | (cp & 0x3F));
		} else {
			out += static_cast<char>(0xF0 | (cp >> 18));
			out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
			out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
			out += static_cast<char>(0x80 | (cp & 0x3F));
		}
	}
	dest = out;
}
// --------------------------------------------------------------------------------------
bool TextConv::sameString(const char *str1, const char *str2) {
	return !(str1 == nullptr || str2 == nullptr) && strcmp(str1, str2) == 0;
};
// --------------------------------------------------------------------------------------
bool TextConv::sameString(const wchar_t *str1, const wchar_t *str2) {
	return !(str1 == nullptr || str2 == nullptr) && std::wcscmp(str1, str2) == 0;
};
// --------------------------------------------------------------------------------------
bool TextConv::sameText(std::string lhs, std::string rhs) {
	auto tolower_l = [](char c) { return std::tolower(c, std::locale()); };
	std::transform(lhs.begin(), lhs.end(), lhs.begin(), tolower_l);
	std::transform(rhs.begin(), rhs.end(), rhs.begin(), tolower_l);
	return lhs == rhs;
}
// --------------------------------------------------------------------------------------
bool TextConv::sameText(std::wstring lhs, std::wstring rhs) {
	auto towlower_l = [](wchar_t wc) { return std::tolower(wc, std::locale()); };
	std::transform(lhs.begin(), lhs.end(), lhs.begin(), towlower_l);
	std::transform(rhs.begin(), rhs.end(), rhs.begin(), towlower_l);
	return lhs == rhs;
}
// --------------------------------------------------------------------------------------
size_t TextConv::pos(const char *subStr, std::string const &str, size_t offSet) {
	const size_t result = str.find(subStr, offSet);
	return (result == std::string::npos) ? 0 : result + 1;
}
// --------------------------------------------------------------------------------------
size_t TextConv::pos(const wchar_t *subStr, std::wstring const &wstr, size_t offSet) {
	const size_t result = wstr.find(subStr, offSet);
	return (result == std::wstring::npos) ? 0 : result + 1;
}
