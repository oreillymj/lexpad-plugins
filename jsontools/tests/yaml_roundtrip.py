#!/usr/bin/env python3
"""Checks that jt_cli's JSON-to-YAML output reads back (with PyYAML, a YAML 1.1 parser) as the
same data as the JSON. usage: yaml_roundtrip.py JT_CLI FILE.json [FILE.json...]
With no files, a built-in set of tricky values is used."""
import json
import math
import subprocess
import sys
import tempfile

import yaml

TRICKY = {
    "strings": ["", " ", "true", "True", "no", "NO", "yes", "on", "off", "y", "n", "null", "Null", "~",
                "1", "-1", "+1", "1.5", ".5", "1e3", "1E+20", "0x1F", "0o17", "012", "0b101", "1_000",
                "1:20", "1:20:30.5", ".inf", "-.Inf", ".nan", "2001-12-14", "2001-12-14t21:59:43.10-05:00",
                "<<", "=", "-", "--", "---", "...", "- x", "-x", "?", "? x", ":", ":x", "x:", "a: b", "a:b",
                "#c", "a #c", "a#c", "[a]", "{a}", "a,b", "&a", "*a", "!a", "|", ">", "'", '"', "%a", "@a", "`a",
                "tab\there", "new\nline", "trailing\n", "two\n\n", "\nleading", "cr\rhere", "nul\0x",
                "bell\x07", "esc\x1b", "nbsp x", "nel\u0085x", "ls x", "bom﻿x", "emoji \U0001F600",
                "café", "  lead", "trail  ", "line1\nline2 \nline3", "indent\n  more\n    most",
                "back\\slash", "quote'single", 'quote"double', "both'\"", "\\n literal"],
    "keys": {"": 1, "true": 2, "1": 3, "a b": 4, "a: b": 5, "-": 6, "x:": 7, "#": 8, "new\nline": 9, "é": 10},
    "numbers": [0, -0.0, 1, -1, 1.5, 1e20, 1e-7, 123456789012345678, 2.5e-300, 1.7976931348623157e308],
    "nested": [[], {}, [[]], [{}], [[1, 2], [3, [4, {"a": [5]}]]], {"a": {"b": {"c": []}}}],
    "mixed": [{"a": 1, "b": [1, {"c": "d"}], "e": {}}, None, True, False],
    "k8s": {"apiVersion": "apps/v1", "kind": "Deployment", "metadata": {"name": "web", "labels": {"app": "web"}},
            "spec": {"replicas": 3, "template": {"spec": {"containers": [
                {"name": "web", "image": "nginx:1.25", "ports": [{"containerPort": 80}],
                 "args": ["--port=80", "-v"], "env": [{"name": "A", "value": "1"}],
                 "command": ["sh", "-c", "echo hi\nexit 0\n"]}]}}}},
}


def same(a, b):
    if isinstance(a, float) and isinstance(b, float) and math.isnan(a) and math.isnan(b):
        return True
    if isinstance(a, bool) or isinstance(b, bool):
        return type(a) is type(b) and a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return a == b
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
    return type(a) is type(b) and a == b


def check(cli, path, data):
    out = subprocess.run([cli, 'yaml', path], capture_output=True, text=True, check=True).stdout
    try:
        back = yaml.safe_load(out)
    except yaml.YAMLError as e:
        print(f'FAIL {path}: YAML did not parse: {e}\n{out}')
        return False
    if not same(data, back):
        # find the differing members for the report
        if isinstance(data, dict):
            for k in data:
                sub = back.get(k) if isinstance(back, dict) else None
                if not same(data[k], sub):
                    if isinstance(data[k], list) and isinstance(sub, list):
                        for x, y in zip(data[k], sub):
                            if not same(x, y):
                                print(f'FAIL {path}: [{k}] {x!r} came back as {y!r}')
                    else:
                        print(f'FAIL {path}: [{k}] {data[k]!r} came back as {sub!r}')
        else:
            print(f'FAIL {path}: differs')
        return False
    return True


def main():
    cli = sys.argv[1]
    files = sys.argv[2:]
    ok = True
    if not files:
        with tempfile.NamedTemporaryFile('w', suffix='.json', delete=False, encoding='utf-8') as f:
            json.dump(TRICKY, f, ensure_ascii=False)
            files = [f.name]
    for path in files:
        with open(path, encoding='utf-8') as f:
            data = json.load(f)
        ok &= check(cli, path, data)
    print('all round-trips OK' if ok else 'round-trip FAILURES')
    sys.exit(0 if ok else 1)


main()
