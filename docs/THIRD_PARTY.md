# Third-party components and licences

Inventory for the Windows x64 build (2026-11-10). It lists what the portable
folder and the installer ship, what they do not, and what the licence of each
part asks of whoever redistributes it. This is an engineering inventory, not
legal advice. No public licence for ZeroDay Scanner itself is selected yet, so
the build is a development preview and has not been released publicly. The build
is unsigned.

The packaged folder carries this file as `THIRD-PARTY-NOTICES.md`, plus the
`notices\` folder, `third_party\` (original licence and NOTICE files) and
`notices\Qt-SBOM\` (Qt's own SPDX documents for the modules below).

## Qt 6.8.3 (dynamically linked, LGPLv3 option)

Source: official prebuilt MSVC 2022 x64 kit. Qt modules are offered under
`LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`
(as declared in the shipped SBOMs). ZeroDay Scanner uses the LGPL-3.0 option.

| Module (DLL) | Used for |
|---|---|
| Qt6Core, Qt6Gui | application core, images, text |
| Qt6Network | local network interfaces/state only; no outbound requests by default |
| Qt6Sql + `sqldrivers\qsqlite.dll` | local SQLite database |
| Qt6Qml, Qt6QmlModels, Qt6QmlWorkerScript, Qt6Quick, Qt6QuickControls2 (+ Impl/Templates2), Qt6QuickDialogs2 (+ Utils/QuickImpl), Qt6QuickLayouts, Qt6QuickShapes and the `qml\` modules from `windeployqt --qmldir qml` | user interface |
| Qt6Svg + `imageformats`, `iconengines` | Lucide icons, brand artwork |
| Qt6Widgets | notification-area icon only (`QSystemTrayIcon`); the backend library and tests do not link it |
| `platforms\qwindows.dll`, `styles`, `tls`, `networkinformation`, `generic`, `translations` | Windows platform plugin and plugins windeployqt adds for the modules above |

The exact file list is in `manifest-sha256.json` of each package; the Qt
version and plugin set come from `windeployqt` and are not edited by hand.

LGPLv3 obligations for the redistributor of this build:

- Qt is linked dynamically (separate DLLs and plugins in the install folder);
  it is not statically linked or merged into `zeroday_scanner.exe`, so a user
  can replace the Qt DLLs with a modified build of the same Qt version. Do not
  repack the application so that this is no longer possible.
- Ship the licence texts and say that Qt is used under LGPLv3. The Qt SBOMs and
  `START-HERE.txt` do this; the full LGPL-3.0 and GPL-3.0 texts must also be
  supplied with a public release (take them from the Qt kit's `Licenses` or from
  https://www.gnu.org/licenses/) - this is **open** and not yet in the package.
- Offer the corresponding Qt source: Qt 6.8.3 sources are at
  https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/ ; the kit
  used is unmodified. Keep the offer valid for the period LGPL requires.
- State any changes to Qt (none are made) and do not forbid reverse engineering
  needed to debug a modified Qt (there is no such clause in the installer).
- Qt's own third-party code (for example in Qt Base) has further notices in
  the Qt SBOMs and Qt documentation; review them before a public release.
- Distribution decisions (LGPL versus a commercial Qt licence) belong to the
  owner; the commercial option would change these obligations.

## SQLite

The SQLite engine inside `qsqlite.dll` is public domain (https://sqlite.org/copyright.html).
The app does not ship a separate SQLite DLL. Schema migrations live in
`src/storage`. A plain SQLite file is not encrypted and is never described as
encrypted.

## Microsoft Visual C++ runtime

`vcruntime140.dll`, `vcruntime140_1.dll`, `msvcp140*.dll` and `concrt140.dll`
(whichever the Visual Studio redistributable folder holds) are copied app-locally
from the Visual Studio installation that built the app, under Microsoft's
redistributable terms for Visual Studio. The installer excludes
`vc_redist.x64.exe`. The Universal CRT comes with Windows 10/11 and is not copied.
These DLLs are not serviced by Windows Update; rebuild to pick up runtime fixes.

## Upstream code and data

| Item | Licence | Where |
|---|---|---|
| Zero Breach (reference commit `1c7e9b6d...`): C++ ports of boundary matching, artifact categories, evidence grading, HSTS fingerprints | Apache-2.0 with NOTICE (archivegenocide.com) | `third_party\zero-breach\LICENSE`, `NOTICE`; `docs\ATTRIBUTION.md` |
| Published indicators (`assets/indicators/adfection_iocs.txt`, `package_iocs.txt`, compiled into the executable) | CC0 grant for the upstream IOC data; provenance kept in the file | `notices\INDICATORS.md` |
| Two research rules (`apt_candiru.yar`, `win_devilstongue_auto.yar`, compiled into the executable) | Detection Rule License 1.1 and CC BY-SA 4.0, unchanged, not covered by the CC0 grant | `third_party\candiru\` |
| Natural Earth land outlines (`assets/map/land.geojson`) | Public domain | `notices\MAP.md` |
| IBM Plex Sans (variable font) | SIL Open Font License 1.1 | `notices\IBM-PLEX-OFL.txt` |
| Lucide 0.468.0 icons | ISC | `notices\LUCIDE-ISC.txt` |
| Brand artwork | supplied by the owner; no extra licence inferred | `assets\brand\README.md` |

The cleanup catalog `assets/cleanup/rules.json` is project-authored data.

## Optional YARA-X 1.21.0 (not bundled by default)

`yara_x_capi.dll` (BSD-3-Clause, `third_party\yara-x\LICENSE`) is copied into the
package only when the checksum-pinned kit exists under the git-ignored
`dependencies\` folder at packaging time. Without it the pattern engine is
disabled and the app says so. A package built without the kit does not contain
the DLL; check `manifest-sha256.json` for which case applies.

## Build and test tools (not shipped)

CMake, Ninja, MSVC, Inno Setup 6 (to build the installer), Python 3 for schema
and contrast tests. None of their code is part of the package except the MSVC
runtime above and the small Inno setup/uninstall stub, which is covered by the
Inno Setup licence that permits distributing generated installers.

## Not covered here

Linux, Android and Apple builds have no inventory because they are not built
(PLAN.md M6 stays open for them). Code signing is not done; no certificate is
held.
