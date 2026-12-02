# Licences and attribution

This repository ports Notepad++ plugins to Linux (GTK 3). Most of what it builds was written
by the plugins' own authors; the port adds build scripts, patches and Linux replacements for the
Windows-only parts. Each plugin keeps its own licence, so the repository is under several.

## The port's own files

The files written for the port, outside the plugin folders' derived code, are:

- `build-all.sh`, `common.sh` and each `<plugin>/build.sh`
- this repository's documentation and GitHub workflow

They are Copyright © 2026 Michael OReilly and are distributed under the
**GNU General Public License, version 3 or later** (GPL-3.0-or-later), the licence of Notepad++
itself. The full text is in [`LICENSE`](LICENSE).

## The plugins

Each `<plugin>/` folder holds patches to that plugin's upstream source (`patches/`) and Linux
replacement files (`linux/`). They are derived from the plugin, so they are distributed under the
plugin's licence, as listed below. The upstream source is fetched at build time from the
listed project and is not stored here.

| Folder | Plugin | Authors | Licence | Upstream |
|---|---|---|---|---|
| `compareplus` | ComparePlus | Jean-Sébastien Leroy, Ty Landercasper, Pavel Nedev | GPL-3.0-or-later | [pnedev/comparePlus](https://github.com/pnedev/comparePlus) |
| `editorconfig` | EditorConfig | EditorConfig Team | GPL-2.0-or-later | [editorconfig/editorconfig-notepad-plus-plus](https://github.com/editorconfig/editorconfig-notepad-plus-plus) |
| `filetools` | FileTools | Datamodder | MIT | [dm-utils/filetools](https://github.com/dm-utils/filetools) |
| `fingertext` | FingerText | Tom Lam | MIT | [erinata/FingerText](https://github.com/erinata/FingerText) |
| `htmltag` | HTML Tag | Robert Di Pardo and contributors; Martijn Coppoolse (original) | MPL-2.0 | [rdipardo/nppHTMLTag](https://github.com/rdipardo/nppHTMLTag) |
| `indentbyfold` | IndentByFold | Ben Bluemel, Frank Fesevur | GPL-2.0-or-later | [ffes/indentbyfold](https://github.com/ffes/indentbyfold) |
| `jsontools` | JsonTools | Mark Johnston Olson (molsonkiko); C++ reimplementation for this port | Apache-2.0 | [molsonkiko/JsonToolsNppPlugin](https://github.com/molsonkiko/JsonToolsNppPlugin) |
| `jsonviewer` | JSON Viewer | Kapil Ratnani, Rajendra Singh and contributors | MIT | [NPP-JSONViewer/JSON-Viewer](https://github.com/NPP-JSONViewer/JSON-Viewer) |
| `multiclipboard` | MultiClipboard | LoonyChewy; GTK reimplementation for this port | GPL-2.0-or-later | [npp-plugins (SourceForge)](https://sourceforge.net/projects/npp-plugins/files/MultiClipboard/) |
| `nppexport` | NppExport | Harry (original); chcg and contributors | GPL-2.0-or-later | [chcg/NPP_ExportPlugin](https://github.com/chcg/NPP_ExportPlugin) |
| `textfx2` | TextFX2 | Don Ho, Chris Severance (TextFX), rainman74 (TextFX2) | GPL-3.0-or-later | [rainman74/npptextfx2](https://github.com/rainman74/npptextfx2) |
| `xmltools` | XML Tools | Nicolas Crittin and contributors | GPL-3.0-or-later | [morbac/xmltools](https://github.com/morbac/xmltools) |
| `yamltools` | YAML Tools | Written for this port; uses the JsonTools engine (Mark Johnston Olson) | Apache-2.0 | — |

The `jsontools`, `multiclipboard` and `yamltools` folders are reimplementations rather than
patches; they are distributed under the licence of the plugin they reimplement (YAML Tools under
that of the JsonTools engine it includes).

## Libraries built into the plugins

| Library | Used by | Authors | Licence |
|---|---|---|---|
| [EditorConfig C Core](https://github.com/editorconfig/editorconfig-core-c) | EditorConfig | EditorConfig Team, Hong Xu, Trey Hunner | BSD-2-Clause |
| [Boost.Regex](https://www.boost.org/) | ComparePlus | John Maddock | BSL-1.0 |
| [JSON for Modern C++](https://github.com/nlohmann/json) | ComparePlus | Niels Lohmann | MIT |
| [libxml2, libxslt, libexslt](https://gitlab.gnome.org/GNOME/libxml2) | XML Tools | Daniel Veillard, Thomas Broyer, Charlie Bozeman and contributors | MIT |
| [miniLZO](https://www.oberhumer.com/opensource/lzo/) | TextFX2 | Markus F.X.J. Oberhumer | GPL-2.0-or-later |
| [RapidJSON](https://github.com/NPP-JSONViewer/rapidjson) | JSON Viewer | THL A29 Limited (Tencent), Milo Yip | MIT |
| [libyaml](https://github.com/yaml/libyaml) | FileTools, YAML Tools | Kirill Simonov, Ingy döt Net | MIT |
| [SimpleIni](https://github.com/brofield/simpleini) | HTML Tag | Brodie Thiesfield | MIT |
| [SQLite](https://sqlite.org/) | FingerText | D. Richard Hipp and others | Public domain |

[`copyright`](copyright) has the full notices in Debian format; the editor's packages include it.

## Notepad++

The plugins are built against the plugin SDK of
[Notepad++ for Linux](https://github.com/oreillymj/notepad-plus-plus/tree/linux-port), which
includes Notepad++'s plugin headers. Notepad++ is Copyright © Don Ho and the Notepad++
contributors and is distributed under the GNU General Public License, version 3 or later.

## Using them together

All of these licences are compatible with GPL-3.0-or-later, so the editor and the plugins can be
built and distributed together, as the packages are. GPL-2.0-or-later code is used under version 3,
and MPL-2.0 permits combination with GPL code.
