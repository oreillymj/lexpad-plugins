// Datamodder File Tools for Notepad++ for Linux: Parquet via the duckdb command-line program.
// Same queries and behaviour as the Windows parquet_tools.cpp of https://github.com/dm-utils/filetools
// (MIT licence); processes and temporary files use GLib instead of CreateProcess / Win32 files.
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string>
#include <vector>
#include "parquet_tools.h"
#include "yaml_convert.h"

namespace parquet {
namespace {
std::string narrow(const std::wstring& w)
{
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w.c_str()), static_cast<glong>(w.size()), nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

std::wstring widen(const std::string& s)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s.c_str(), static_cast<glong>(s.size()), &n);
	std::wstring r(reinterpret_cast<wchar_t*>(u), static_cast<size_t>(n));
	g_free(u);
	return r;
}

bool file_exists(const std::string& p) { return g_file_test(p.c_str(), G_FILE_TEST_IS_REGULAR); }

// Single quotes are doubled so the path is safe inside a DuckDB SQL string literal.
std::string sql_path(const std::string& p)
{
	std::string r;
	for (char c : p) {
		r += c;
		if (c == '\'') r += '\'';
	}
	return r;
}

bool is_conv_err(const std::string& s) { return !s.empty() && s[0] == '\001'; }

// Run duckdb with an argument vector (no shell), capturing stdout+stderr.
int run_duck(const std::string& duck, const std::vector<std::string>& args, std::string& out)
{
	std::vector<gchar*> argv;
	argv.push_back(const_cast<gchar*>(duck.c_str()));
	for (const auto& a : args) argv.push_back(const_cast<gchar*>(a.c_str()));
	argv.push_back(nullptr);
	gchar* so = nullptr;
	gchar* se = nullptr;
	gint status = 0;
	GError* err = nullptr;
	if (!g_spawn_sync(nullptr, argv.data(), nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, &so, &se, &status, &err)) {
		g_clear_error(&err);
		return -1;
	}
	out = std::string(so ? so : "") + std::string(se ? se : "");
	g_free(so);
	g_free(se);
	if (WIFEXITED(status)) return WEXITSTATUS(status);
	return 1;
}
} // namespace

std::wstring find_duckdb(const std::string& hint_utf8, const std::wstring& beside_dir)
{
	if (!hint_utf8.empty() && file_exists(hint_utf8)) return widen(hint_utf8);
	if (gchar* p = g_find_program_in_path("duckdb")) {
		std::wstring r = widen(p);
		g_free(p);
		return r;
	}
	if (!beside_dir.empty()) {
		std::string p = narrow(beside_dir);
		if (p.back() != '/') p += '/';
		p += "duckdb";
		if (file_exists(p)) return widen(p);
	}
	return L"";
}

// A full command line (used by the Windows CLI); run through the shell here.
int run_capture(const std::wstring& cmdline, std::string& out)
{
	std::string sh = narrow(cmdline);
	return run_duck("/bin/sh", {"-c", sh}, out);
}

std::string read_parquet(const std::wstring& duck, const std::wstring& parquet_path, Fmt fmt, long limit, std::string& out)
{
	std::string path = narrow(parquet_path);
	if (!file_exists(path)) return "parquet file not found";
	// YAML has no DuckDB writer: ask for JSON and convert afterwards.
	std::string flag = (fmt == Fmt::Csv) ? "-csv" : "-json";
	std::string sql = "SELECT * FROM read_parquet('" + sql_path(path) + "')";
	if (limit > 0) sql += " LIMIT " + std::to_string(limit);
	out.clear();
	int code = run_duck(narrow(duck), {flag, "-c", sql}, out);
	if (code != 0) {
		std::string m = out.empty() ? "duckdb could not be started" : out.substr(0, 2000);
		out.clear();
		return m;
	}
	if (fmt == Fmt::Yaml) {
		std::string y = json_to_yaml(out);
		if (is_conv_err(y)) {
			out.clear();
			return "JSON -> YAML failed: " + y.substr(1);
		}
		out.swap(y);
	}
	return "";
}

std::string write_parquet(const std::wstring& duck, const std::string& payload_in, Fmt from, const std::wstring& out_path)
{
	std::string payload = payload_in;
	const char* tmp_ext = (from == Fmt::Csv) ? ".csv" : ".json";
	if (from == Fmt::Yaml) {
		if (!yaml_convert_available()) return yaml_validate("");
		std::string j = yaml_to_json(payload);
		if (is_conv_err(j)) return "YAML -> JSON failed: " + j.substr(1);
		payload.swap(j);
	}
	// DuckDB reads files, not pipes: spill the payload to a temp file.
	gchar* tmpl = g_strdup_printf("ft_XXXXXX%s", tmp_ext);
	gchar* in = nullptr;
	gint fd = g_file_open_tmp(tmpl, &in, nullptr);
	g_free(tmpl);
	if (fd < 0) return "could not write a temporary file";
	close(fd);
	if (!g_file_set_contents(in, payload.data(), (gssize)payload.size(), nullptr)) {
		g_unlink(in);
		g_free(in);
		return "could not write a temporary file";
	}
	std::string reader = (from == Fmt::Csv) ? "read_csv_auto" : "read_json_auto";
	std::string sql = "COPY (SELECT * FROM " + reader + "('" + sql_path(in) + "')) TO '" + sql_path(narrow(out_path)) + "' (FORMAT PARQUET)";
	std::string res;
	int code = run_duck(narrow(duck), {"-c", sql}, res);
	g_unlink(in);
	g_free(in);
	if (code != 0) return res.empty() ? "duckdb could not be started" : res.substr(0, 2000);
	return "";
}
} // namespace parquet
