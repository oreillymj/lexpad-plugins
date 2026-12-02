# JsonTools engine tests

The C++ engine is checked against upstream's own unit tests (JsonToolsNppPlugin/Tests/*.cs),
extracted into JSON with `extract_cs_tests.py`. With upstream checked out in `$UP`:

```sh
T=$UP/JsonToolsNppPlugin/Tests
X=tests/extract_cs_tests.py
python3 $X $T/RemesPathTests.cs Query_DesiredResult > /tmp/rp_cases.json
python3 $X $T/JsonSchemaValidatorTests.cs SchemaValidatesJson > /tmp/schema_cases.json
python3 $X $T/JsonTabularizerTests.cs 'block:var testcases = new string\[\]\[\]' > /tmp/tab_cases.json
python3 $X $T/JsonTabularizerTests.cs 'block:var csvTestcases = new \(' > /tmp/csv_cases.json
python3 $X $T/JsonParserTests.cs 'block:var testcases = new \(string inp, string desiredOut, string\[\] desiredLint\)\[\]' > /tmp/lint_cases.json
python3 $X $T/JsonParserTests.cs 'block:var testcases = new \(string input, string desiredOutStr\)\[\]' > /tmp/jsonl_cases.json
```

Build (engine sources plus one test file, linked with glib-2.0) and run:

| program | cases |
|---|---|
| `rp_test /tmp/rp_cases.json` | RemesPath queries (485) |
| `schema_test /tmp/schema_cases.json $UP/testfiles` | JSON Schema validation (183) |
| `misc_test tab\|csv\|lint\|jsonl /tmp/<mode>_cases.json` | JSON to records, CSV, parser lint, JSON Lines |
| `yaml_roundtrip.py jt_cli [files]` | JSON to YAML reads back (PyYAML) as the same data |

Known deliberate differences from upstream: pretty-printers use the document's line ending
(the tests compare with `\n`), JSON to YAML quotes ambiguous strings, and JSON to CSV keeps the
path values for rows made from empty arrays.
