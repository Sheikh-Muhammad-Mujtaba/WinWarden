# Package scanner (M18)

Static, read-only check of installed packages (PLAN.md section 10). It never
executes, `require`s, imports, installs or removes anything, never runs a package
manager, and never contacts a registry or any other host.

## What is scanned

- npm packages in `node_modules` (including scoped packages, nested
  `node_modules` and the real folders under the pnpm `.pnpm` store; links are not
  followed).
- Python packages in `site-packages` (package folders, loose `.py`/`.pth` files and
  `*.dist-info` names for the offline list).
- VS Code / Cursor / Windsurf extensions in `.vscode\extensions`-style folders.
- Project folders: only `package.json` install scripts and the files they run.

Not opened: wheels, `.vsix` and other archives, global stores that were not
chosen, compiled or binary files. Source files over 1 MiB, more than 300 files or
12 MiB per package, and more than 2 GiB in total are skipped and shown as
coverage gaps; they are never reported as clean.

## Rules (rule set version 1)

| Rule id | Strength | Fires when |
|---|---|---|
| `package.ioc.known_malicious` | IOC | exact name and version match in the offline list |
| `package.install_script.exec` | strong | preinstall/install/postinstall downloads, decodes or runs code (curl, wget, iwr, `powershell -enc`, `node -e`, pipe to a shell...) |
| `package.install_script.shell` | medium | install script starts `sh -c`, `bash -c`, `cmd /c` or PowerShell |
| `package.decode_exec` | strong | `eval`, `Function`, `vm.runIn*`, Python `exec`/`eval` or PowerShell `iex` within 240 bytes of a decoder (base64, hex, `fromCharCode`, zlib, marshal) |
| `package.sensitive_access_egress` | strong | one file names credentials, keys or wallet data and also contains network or exfiltration endpoints |
| `package.native_drop` | medium | install-time code names an executable or library together with a download or write call |
| `package.python.pth_exec` | strong | a `.pth` import line executes, decodes or fetches code |
| `package.obfuscation.hex_identifiers` | weak | 30 or more `_0x1a2b`-style identifiers |
| `package.obfuscation.encoded_literal` | weak | a 1,500-character high-entropy base64 run or a 1,024-character hex run (data images, fonts and inline source maps are excluded) |
| `package.typosquat` | weak | the name is one edit from a bundled popular name (a short list; not an exhaustive check) |

Classification: weak signals alone are `low` needs-review and stay on the
Packages page; any strong or medium signal is `medium` needs-review and also
creates a finding; only an exact IOC match is `high` known-malicious. Heuristics
never reach `high`, and the wording never calls a heuristic result malicious.
Minified or obfuscated code alone is at most `low`.

Encoded text may be decoded in memory (at most 96 bytes and two layers) to show
a preview; it is never written anywhere or executed.

## Findings and quarantine

Medium and high packages write findings through the existing tables (a scan row,
`file_contents`, `file_observations`, `findings`, `coverage`) with the SHA-256 of
the analysed bytes, the rule id and version, and the evidence grade (`on-disk` for
an IOC match, `file-pattern` for heuristics). One finding is created per file that
carries a medium or strong signal (the manifest for an IOC match), at most 10 per
package. From the Findings page each file can be trusted, ignored or quarantined
through the existing response service (revalidation applies). Whole-package
removal is not available until the batch removal update; remove a package with
your package manager and rotate any credential it could read.

## Offline known-malicious list

`assets/indicators/package_iocs.txt`, loaded by `loadPackageIocs()`. **The bundled
list contains only four clearly synthetic test entries and detects nothing in the
wild.** The page says so. Line format:

```
# as-of: YYYY-MM-DD
# source: where the data comes from
# license: license of the data
# synthetic: false
ecosystem|name|version|reference|note
```

`ecosystem` is `npm`, `python` or `editor`; `version` is exact or `*`. To use a
published list (for example the OpenSSF malicious-packages repository, Apache-2.0,
or OSV `MAL-` advisories, CC-BY 4.0), convert it to this format offline, keep its
license and attribution text next to the file, and set the header truthfully.
References are text only and are never contacted.

## YARA-X

Not used. The existing pattern engine scans a whole root with its own embedded
rule files and has no per-file API; a separately licensed package rule pack would
need that API and the optional YARA-X kit, which is not present in a default build.
