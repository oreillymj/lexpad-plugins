#!/usr/bin/env python3
"""Extracts JsonTools' C# test cases (pairs of string arguments to a constructor such as
Query_DesiredResult) into JSON, so the C++ port can be checked against the same expectations.

usage: extract_cs_tests.py FILE.cs CONSTRUCTOR_NAME > cases.json
String arguments may be regular, verbatim (@"...") or interpolated ($"...{fooStr}...") literals
joined with '+'; identifiers fooStr / fooLen are substituted with the test input's values.
"""
import json
import re
import sys

src = open(sys.argv[1], encoding='utf-8-sig').read()
ctor = sys.argv[2]

# the test input and its length, as defined in RemesPathTests.cs
FOO = ('{"foo": [[0, 1, 2], [3.0, 4.0, 5.0], [6.0, 7.0, 8.0]], '
       '"bar": {"a": false, "b": ["a`g", "bah"]}, "baz": "z", '
       '"quz": {}, "jub": [], "guzo": [[[1]], [[2], [3]]], "7": [{"foo": 2}, 1], "_": {"0": 0}}')
VARS = {'fooStr': FOO, 'fooLen': '8'}


def skip_ws(s, i):
    while i < len(s):
        if s[i].isspace():
            i += 1
        elif s.startswith('//', i):
            i = s.index('\n', i) + 1
        elif s.startswith('/*', i):
            i = s.index('*/', i) + 2
        else:
            break
    return i


def parse_literal(s, i):
    verbatim = interp = False
    while s[i] in '@$':
        verbatim |= s[i] == '@'
        interp |= s[i] == '$'
        i += 1
    assert s[i] == '"', s[i:i + 40]
    i += 1
    out = []
    while True:
        c = s[i]
        if verbatim:
            if c == '"':
                if s[i + 1] == '"':
                    out.append('"'); i += 2; continue
                return ''.join(out), i + 1
            if interp and c == '{':
                if s[i + 1] == '{':
                    out.append('{'); i += 2; continue
                j = s.index('}', i); out.append(VARS[s[i + 1:j].strip()]); i = j + 1; continue
            if interp and c == '}' and s[i + 1] == '}':
                out.append('}'); i += 2; continue
            out.append(c); i += 1; continue
        if c == '"':
            return ''.join(out), i + 1
        if c == '\\':
            n = s[i + 1]
            simple = {'n': '\n', 't': '\t', 'r': '\r', '"': '"', '\\': '\\', "'": "'", '0': '\0', 'b': '\b', 'f': '\f'}
            if n in simple:
                out.append(simple[n]); i += 2; continue
            if n == 'u':
                out.append(chr(int(s[i + 2:i + 6], 16))); i += 6; continue
            if n == 'x':
                m = re.match(r'[0-9a-fA-F]{1,4}', s[i + 2:]); out.append(chr(int(m.group(0), 16))); i += 2 + len(m.group(0)); continue
            raise ValueError('escape ' + s[i:i + 6])
        if interp and c == '{':
            if s[i + 1] == '{':
                out.append('{'); i += 2; continue
            j = s.index('}', i); out.append(VARS[s[i + 1:j].strip()]); i = j + 1; continue
        if interp and c == '}' and s[i + 1] == '}':
            out.append('}'); i += 2; continue
        out.append(c); i += 1


def parse_expr(s, i):
    parts = []
    while True:
        i = skip_ws(s, i)
        if s[i] in '@$"':
            v, i = parse_literal(s, i)
        elif s.startswith('new string(', i):   # new string(char, count)
            args, i = parse_list(s, i + len('new string('), ')')
            v = args[0] * args[1]
        else:
            m = re.match(r'[A-Za-z_][A-Za-z_0-9.]*', s[i:])
            name = m.group(0)
            if name in ('true', 'false') and not parts:   # a bool argument (e.g. shouldValidate)
                return name == 'true', skip_ws(s, i + len(name))
            if name not in VARS:
                raise ValueError('unknown identifier ' + name)
            v = VARS[name]; i += len(name)
        parts.append(v)
        i = skip_ws(s, i)
        if s[i] == '+':
            i += 1; continue
        return ''.join(parts), i


# string variables defined in the test file from literals (e.g. string fooSchema = "...";)
for m in re.finditer(r'\b(?:string|var)\s+(\w+)\s*=\s*(?=[@$"])', src):
    try:
        v, _ = parse_expr(src, m.end())
        VARS.setdefault(m.group(1), v)
    except Exception:
        pass

def fix_surrogates(v):
    """C# surrogate-pair escapes (\\uD83D\\uDE00) -> one character"""
    if isinstance(v, str):
        return v.encode('utf-16', 'surrogatepass').decode('utf-16', 'surrogatepass')
    if isinstance(v, list):
        return [fix_surrogates(x) for x in v]
    return v


def parse_value(s, i):
    """a tuple (...), an array new T[] {...}, a char 'c', null/true/false, an int, or a string expression"""
    i = skip_ws(s, i)
    if s[i] == '(':
        vals, i = parse_list(s, i + 1, ')')
        return vals, i
    m = re.match(r'new\s*[A-Za-z_<>,\s]*(?:\[\])+\s*\{', s[i:])
    if m:
        return parse_list(s, i + m.end(), '}')
    if s[i] == "'":
        j = i + 3 if s[i + 1] == '\\' else i + 2   # 'c' or '\c'
        lit = s[i + 1:j]
        simple = {'\\t': '\t', '\\n': '\n', '\\r': '\r', "\\'": "'", '\\"': '"', '\\\\': '\\', '\\0': '\0'}
        return simple.get(lit, lit), j + 1
    m = re.match(r'(null|true|false)\b', s[i:])
    if m:
        return {'null': None, 'true': True, 'false': False}[m.group(1)], i + m.end()
    m = re.match(r'-?\d+\b', s[i:])
    if m:
        return int(m.group(0)), i + m.end()
    return parse_expr(s, i)


def parse_list(s, i, close):
    vals = []
    while True:
        i = skip_ws(s, i)
        if s[i] == close:
            return vals, i + 1
        v, i = parse_value(s, i)
        vals.append(v)
        i = skip_ws(s, i)
        if s[i] == ',':
            i += 1


if ctor.startswith('block:'):
    # all the items of the array literal that follows the first match of the regex
    m = re.search(ctor[len('block:'):], src)
    i = src.index('{', m.end())
    vals, _ = parse_list(src, i + 1, '}')
    json.dump(fix_surrogates(vals), sys.stdout, ensure_ascii=True, indent=0)
    sys.exit(0)

cases = []
for m in re.finditer(r'new\s+' + re.escape(ctor) + r'\s*\(', src):
    i = m.end()
    try:
        args = []
        while True:
            v, i = parse_expr(src, i)
            args.append(v)
            i = skip_ws(src, i)
            if src[i] == ',':
                i += 1; continue
            if src[i] == ')':
                break
            raise ValueError('unexpected ' + src[i:i + 30])
        cases.append(args)
    except Exception as e:  # e.g. a non-literal argument: report and skip
        line = src.count('\n', 0, m.start()) + 1
        print(f'skipped case at line {line}: {e}', file=sys.stderr)
json.dump(fix_surrogates(cases), sys.stdout, ensure_ascii=True, indent=0)
