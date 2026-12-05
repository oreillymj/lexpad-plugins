# NotepadPP_Linux: plugins

> **Disclaimer: this project is not endorsed, supported or maintained in any way by the original
> developers of the [upstream editor](https://github.com/notepad-plus-plus/notepad-plus-plus).
> Please don't report problems with it to them.**

Native Linux (GTK 3) ports of [upstream editor](https://github.com/notepad-plus-plus/notepad-plus-plus) plugins, for NotepadPP_Linux, the Linux
editor in the `linux/` folder of the [NotepadPP_Linux repository](https://github.com/oreillymj/notepad-plus-plus/tree/linux-port). This repository is that folder's
`plugins` submodule: the editor builds without it, and with it the packages bundle the plugins.

## How the ports work

Upstream editor's ([GitHub](https://github.com/notepad-plus-plus/notepad-plus-plus)) plugins are rebuilt from their own sources as Linux shared
objects. A plugin keeps a compatible plugin interface (`setInfo`, `getFuncsArray`, `beNotified`, `messageProc`) and keeps
talking to the editor with `SendMessage()` — `NPPM_*` to the editor's main window handle, `SCI_*` to Scintilla.
The SDK (`linux/sdk/include` in the NotepadPP_Linux repository) provides a small `windows.h` stand-in plus the upstream editor's own `PluginInterface.h`,
`Notepad_plus_msgs.h` and `menuCmdID.h`; the editor implements the messages and the few Win32 calls
plugins use (`MessageBox`, `ShellExecute`, `MultiByteToWideChar`...). Win32 dialogs aren't emulated:
those parts of a plugin are rewritten in GTK (`<name>/linux/`).

Bundled (each under the Plugins menu):

| Plugin | Version | Linux notes |
|---|---|---|
| [EditorConfig](https://github.com/editorconfig/editorconfig-notepad-plus-plus) | 0.4.0, C Core 0.12.9 | unchanged apart from a GTK About box |
| [IndentByFold](https://github.com/ffes/indentbyfold) | 0.7.3 | unchanged |
| [JSON Viewer](https://github.com/NPP-JSONViewer/JSON-Viewer) | 2.2.1 | JSON engine unchanged; tree panel, settings and About in GTK; no toolbar button (Ctrl+Alt+Shift+J shows the panel) |
| [Datamodder File Tools](https://github.com/dm-utils/filetools) | 1.3.1.8, libyaml 0.2.5 | YAML/JSON/CSV engine unchanged; settings and About in GTK; Parquet needs the `duckdb` program on `PATH` (or set in Settings); the `filetools` command-line tool isn't built; upstream's Dutch messages are translated to English (`patches/02-english-messages.patch`) |
| [ComparePlus](https://github.com/pnedev/comparePlus) | 3.0.0 | compare engine unchanged; dialogs and the navigation bar in GTK/cairo; Git/SVN diff use the system libgit2 / libsqlite3 when installed |
| [XML Tools](https://github.com/morbac/xmltools) | 3.1.1.14 | MSXML replaced by libxml2 and libxslt (linked in); dialogs in GTK; no toolbar icons; "Tag auto-close" is greyed out while Preferences › Auto-Completion closes HTML/XML tags |
| [TextFX2](https://github.com/rainman74/npptextfx2) | 2026 snapshot | text tools unchanged; dialogs in GTK |
| [JsonTools](https://github.com/molsonkiko/JsonToolsNppPlugin) | 8.4 (C++ rewrite) | the .NET plugin rewritten in C++: tree view, RemesPath queries, JSON/JSON Lines/CSV, schema validation, sort and pretty/compress |
| YAML Tools | 1.0 (new, libyaml) | YAML check, pretty print, JSON conversion, yamllint-style lint and Kubernetes schema validation (schemas downloaded on demand) |
| [NppExport](https://github.com/chcg/NPP_ExportPlugin) | 0.4.0 | HTML/RTF export and copy, as upstream |
| [HTML Tag](https://github.com/rdipardo/nppHTMLTag) | 1.6.x | tag matching/selection, entity and Unicode encode/decode |
| [MultiClipboard](https://sourceforge.net/projects/npp-plugins/files/MultiClipboard/) | 2.1 | GTK rewrite: clipboard history, paste menu, cyclic paste, viewer panel |
| [FingerText](https://github.com/erinata/FingerText) | 0.5.60 | snippet engine unchanged; SnippetDock and dialogs in GTK; hotspot hooks on key press aren't available |

A plugin that rearranges its menu (Windows plugins do this with the Win32 menu API) uses
`NPPM_LINUX_MENUITEM` from the SDK's `npp_linux.h` instead.

Docked panels (such as JSON Viewer's tree) open in a dock area to the left, right or bottom of the
editor, as the plugin requests; a panel's tab has a close button, and panels that were open when the
editor was closed are reopened at the next start.

Plugins are loaded from `~/.notepadpp-linux/plugins/<Name>/<Name>.so`, `~/.local/share/notepadpp-linux/plugins/<Name>/<Name>.so` (a user copy
overrides the packaged one) and `/usr/lib/notepadpp-linux/plugins/<Name>/<Name>.so`.
Plugins › Installed Plugins... lists what was loaded.

Porting another plugin: copy `indentbyfold/build.sh`, point it at the plugin's repository,
replace the plugin's bundled copies of the upstream editor's headers with forwarders to the SDK ones (as
the existing scripts do), and rewrite any Win32 dialogs in GTK (`GTK_WINDOW(nppData._nppHandle)` is
the editor window). `NPP_DEBUG=1 notepadpp-linux` prints the plugins and commands that were loaded, and
`NPP_RUN_PLUGIN_CMD="Plugin/Item" notepadpp-linux file` runs a plugin command after start-up.

## Building

From the notepad-plus-plus checkout (`git submodule update --init linux/plugins` first):

```sh
linux/build.sh              # the editor and the plugins
linux/build.sh plugins      # the plugins only
linux/plugins/build-all.sh compareplus xmltools   # some of them
```

Each `<name>/build.sh` fetches the plugin's upstream source at a pinned commit (cached in
`linux/build/plugins-src/`, so the first build needs network access), applies
`<name>/patches/*.patch`, overlays `<name>/linux/` and builds
`linux/build/plugins/<Name>/<Name>.so`. EditorConfig also needs `cmake` and `libpcre2-dev`.
Outside a notepad-plus-plus checkout, set `NPP_LINUX` to one's `linux/` folder (see `common.sh`).

`copyright` holds the plugins' licence paragraphs; the editor's package build appends them to
its own when it bundles the plugins.

The `Build` workflow (`.github/workflows/build.yml`) builds each commit into the `linux-port`
branch of the `notepad-plus-plus` repository under the same GitHub account: it makes the `.deb`,
installs it and checks every plugin loads, then builds a Fedora RPM. After changing the plugins,
update the submodule in that branch (`git -C linux/plugins pull && git add linux/plugins`) so its
packages include the change.

## Licence

Each plugin keeps its own licence; the port's own files are GPL-3.0-or-later. [LICENCE.md](LICENCE.md)
lists every plugin, its authors and licence, and the libraries built into them.
