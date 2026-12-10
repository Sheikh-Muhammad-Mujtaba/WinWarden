# Reference and dependency provenance

- Zero Breach: https://github.com/interplains/zero-breach
- Reference commit: `1c7e9b6df81ea45982ec7d0f4fb607ffbbd55e00`.
- Upstream code is Apache-2.0, with NOTICE attribution to archivegenocide.com.
- Upstream IOC data has a separate CC0 grant.
- Optional upstream rules have separate Detection Rule License 1.1 and CC BY-SA
  4.0 terms; copying/adapting them requires retaining their original attribution
  and satisfying the applicable terms. They are not covered by the IOC CC0 grant.

The CC0 indicator feed from the pinned revision is vendored under assets/indicators,
with its original license/provenance file. Apache-2.0 LICENSE and NOTICE are
retained under third_party/zero-breach. Boundary matching, artifact categories,
evidence grading and HSTS fingerprint logic are ported/adapted into C++; the
Python runtime is not required. The indicator date is 2026-10-18 and is shown
in the app. The two unchanged research rules, original provenance and separate
licenses are retained under third_party/candiru. Native YARA-X 1.21.0 comes from
the checksum-pinned official C API release; its BSD license is under
third_party/yara-x. Inert header/pattern fixtures adapt upstream tests.

Natural Earth public-domain land outlines are included under assets/map with
their source notice. Endpoint location data is user-supplied and retains its
own provenance/license; the application does not download a location database.

Qt licenses depend on the chosen modules and distribution model. Use essential
modules deliberately, inventory them, and meet the applicable LGPL/GPL/commercial
terms before distributing binaries. Dynamic linking alone is not the entire
compliance process. No public license for the new project is selected by this file.

Official implementation references:

Brand artwork (WinWarden, from 2026-12-11) comes from two images the owner supplied:
`assets/brand/winwarden-mark-source.webp` and `assets/brand/winwarden-wordmark-source.webp`.
`scripts/prepare_brand.py` crops, scales and places their pixels without redrawing or
recoloring them; only the lettering of the wordmark image is used. No new artwork
license is inferred from the upload. The earlier ZeroDay Scanner artwork was removed
from the working tree and remains in Git history.

- https://doc.qt.io/qt-6/cmake-build-qml-application.html
- https://doc.qt.io/qt-6/qt6-port-to-qt-add-qml-module.html
- https://doc.qt.io/qt-6/qsqldatabase.html
- https://doc.qt.io/qt-6/qsqlquery.html
- https://doc.qt.io/qt-6/qtquick-performance.html
- https://doc.qt.io/qt-6/windows-deployment.html
- https://www.qt.io/development/open-source-lgpl-obligations

## Interface assets (2026-11-07)

- IBM Plex Sans variable upright font: official Google Fonts `ofl/ibmplexsans`,
  SIL Open Font License 1.1. Font and original OFL are in `assets/fonts`.
  Source: https://github.com/google/fonts/tree/main/ofl/ibmplexsans
- Lucide 0.468.0: original SVG files and ISC license in `assets/icons`.
  Source: https://github.com/lucide-icons/lucide/tree/0.468.0
  `scripts/vendor_ui_icons.py` embeds the original SVG markup for theme tinting;
  geometry is unchanged. Runtime rendering uses Qt SVG and display-scale rasterization.
- The portable package includes both asset licenses in `notices`, plus Qt module
  SBOMs. Qt SVG is now an explicit dynamically linked GUI dependency.
- Qt Widgets (dynamically linked, same Qt licence terms as the other modules) is
  used by the executable only, for `QSystemTrayIcon` (notification-area icon and
  pop-ups, M11). The backend library and test runners do not link it.

Bundled font SHA-256: `3b031aa4216174205bd8471f88a49b91f093169e9e87bd5262242bc5967fe2e3`.
