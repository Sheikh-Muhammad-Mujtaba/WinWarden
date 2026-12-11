<a id="readme-top"></a>

<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/winwarden-logo-dark.png">
    <img src="assets/brand/winwarden-logo.png" alt="WinWarden" width="420">
  </picture>

  <h1>WinWarden</h1>

  <p><em>Formerly ZeroDay Scanner.</em></p>

  <p>
    A Windows desktop app that checks your PC against published threat indicators,
    shows which programs are talking to the network, and frees disk space without
    touching the files Windows and your installed programs need.
  </p>

  [![Windows build][ci-badge]][ci-url]
  [![Release][release-badge]][release-url]
  ![Platform][platform-badge]
  ![Status][status-badge]

  <p>
    <a href="https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden/releases">Download</a>
    ·
    <a href="https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden/issues">Report a bug</a>
    ·
    <a href="docs/VERIFICATION.md">What has been tested</a>
  </p>
</div>

<details>
  <summary>Table of contents</summary>
  <ol>
    <li><a href="#about-the-project">About the project</a>
      <ul>
        <li><a href="#what-it-does">What it does</a></li>
        <li><a href="#how-it-keeps-your-files-safe">How it keeps your files safe</a></li>
        <li><a href="#built-with">Built with</a></li>
      </ul>
    </li>
    <li><a href="#getting-started">Getting started</a>
      <ul>
        <li><a href="#install">Install</a></li>
        <li><a href="#build-from-source">Build from source</a></li>
      </ul>
    </li>
    <li><a href="#usage">Usage</a></li>
    <li><a href="#roadmap">Roadmap</a></li>
    <li><a href="#contributing">Contributing</a></li>
    <li><a href="#license">License</a></li>
    <li><a href="#contact">Contact</a></li>
    <li><a href="#acknowledgments">Acknowledgments</a></li>
  </ol>
</details>

## About the project

![WinWarden dashboard][screenshot-dashboard]

WinWarden runs entirely on your PC. It does not upload files, hashes,
network addresses or reports, and it never asks an online reputation service
about anything it finds.

Versions up to 0.2.0 were called ZeroDay Scanner. Version 0.3.0 renamed it to
WinWarden; upgrading moves your existing history, settings and quarantine vault to
the new name automatically.

It started as a Windows port of the ideas in
[Zero Breach](https://github.com/interplains/zero-breach) and grew a disk-cleanup
side once the same file inventory could answer "what is using my space?".

> [!NOTE]
> This is a development preview. It is tested on generated test folders and on the
> development PC, the installer is not code-signed, and it is not a replacement for
> an antivirus product. [docs/VERIFICATION.md](docs/VERIFICATION.md) lists exactly
> what was run and what was not.

### What it does

Security checks:

- Hashes every file in a folder or drive with SHA-256 and compares the results
  offline with 405 published indicators. Indicators are never resolved or contacted.
- Shows the rule and the evidence behind every finding. A file seen in an earlier
  scan is reported as "seen before", not as malicious.
- Checks registry entries, browser data, startup items, services and known driver
  paths, with optional YARA-X patterns.
- Reads npm, Python and VS Code/Cursor packages as text and flags install scripts
  and code that decodes and then runs a payload.
- Quarantines a file you choose, restores it after checking its hash, or deletes it,
  with a journal that survives a crash halfway through.

Network:

- Lists open connections and listening ports (IPv4 and IPv6) with the program that
  owns each one, and draws them as a graph.
- Places public addresses on a map only from a location file you supply. Private
  and reserved addresses are never given a position.

Disk space:

- Storage usage: largest files and folders, space by file type and size range,
  caches and temporary files, logs, and a list of empty folders.
- Duplicates: files with identical content, compared by hash, with a choice of
  which copy to keep.
- Storage & caches: 64 reviewed rules for Windows temp files, browser and app
  caches, AI tool history and old logs. Caches of apps that are open are cleaned too;
  files the app has open are skipped. Large items WinWarden doesn't remove itself, such
  as virtual disks and AI models, are sized with instructions to free them safely.
- Docker: containers, images, volumes and unused build cache with their sizes, removed
  through Docker itself after a confirmation that lists every item. Running containers
  and anything a container still uses are left alone.
- `node_modules` and other dependency folders that a package manager can download
  again.
- Folders and registry keys left behind by programs you uninstalled, each with a
  confidence level and the reasons for it.

System:

- Runs Windows' own DISM, `sfc` and `chkdsk` checks with live output, and their
  repair modes only when you click Repair.
- Read-only scans on a schedule or when files in a folder you watch change. Both
  are off until you turn them on.
- Exports a self-contained HTML report, with an option to hide the computer and
  user names.

![Storage usage page][screenshot-storage]

### How it keeps your files safe

- Storage usage and Duplicates skip the Windows folder, Program Files, ProgramData,
  the Recycle Bin and other system folders, and the install folder of every program
  in Windows' installed-apps list. Files there never appear in a cleanup list.
- Nothing is deleted on its own. Before any removal you see every file, the count
  and the total size. The Recycle Bin is the default, and permanent deletion needs a
  second confirmation.
- Each file is checked again just before it is removed. If it changed since the
  scan, it is skipped and logged.
- Folders the app could not read, or skipped on purpose, are reported as gaps. They
  are never counted as clean.
- Scan history and reports stay in a local SQLite database under
  `%LOCALAPPDATA%\WinWarden`. The database is not encrypted, so treat it as
  sensitive. Settings shows its exact path.

<p align="right">(<a href="#readme-top">back to top</a>)</p>

### Built with

- C++20 with MSVC (Visual Studio 2022)
- [Qt 6.8](https://www.qt.io/) Quick, QML and Qt SQL (SQLite)
- CMake and Ninja
- [YARA-X](https://github.com/VirusTotal/yara-x) C API, optional
- Inno Setup 6 for the Windows installer

<p align="right">(<a href="#readme-top">back to top</a>)</p>

## Getting started

### Install

1. Download `WinWarden-Setup-<version>-x64.exe` from
   [Releases](https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden/releases).
2. Compare its SHA-256 with the `.sha256` file published next to it:
   ```powershell
   Get-FileHash .\WinWarden-Setup-*-x64.exe -Algorithm SHA256
   ```
3. Run the setup. It installs for all users under `Program Files` and asks for
   administrator approval. Because the setup is unsigned, SmartScreen will warn you;
   continue only if the hash matched.

Requires Windows 10 version 1809 or later, or Windows 11, 64-bit. The Qt and
Microsoft C++ runtimes are included. A portable ZIP is published alongside the setup.

### Build from source

Prerequisites:

| Tool | Notes |
|---|---|
| Visual Studio 2022 | MSVC x64, Windows SDK, and the CMake and Ninja components |
| Qt 6.8.3, MSVC 2022 x64 | Core, Gui, Qml, Quick, Quick Controls 2, Quick Dialogs 2, Sql, Network, Svg |
| Python 3 | Only for the schema and contrast tests |
| Inno Setup 6 | Only for building the installer |

Build, test and package from PowerShell:

```powershell
git clone https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden.git
cd WinWarden

# Portable core and its tests; does not need Qt
./scripts/build.ps1 -Preset core-debug

# Desktop app: build, run all 16 test suites, copy the Qt runtime next to the exe
./scripts/build.ps1 -Preset desktop-release -QtRoot 'C:\Qt\6.8.3\msvc2022_64'

# Installer and portable ZIP, written to dist\
./scripts/installer.ps1
```

The scripts locate Visual Studio themselves and install nothing. The app is written to
`build\desktop-release\WinWarden.exe`.

The test suites use generated folders only; they never scan a real user profile or
use real malware. The layout suite renders 544 page, theme, size and data
combinations at 100%, 125%, 150% and 200% scaling and fails on clipped text,
overflow or overlapping controls. Two more checks run with Python:

```powershell
python tests/test_schema.py
python tests/test_ui_contrast.py
```

On Linux only the portable core builds so far:

```sh
cmake --preset core-debug && cmake --build --preset core-debug && ctest --preset core-debug
```

<p align="right">(<a href="#readme-top">back to top</a>)</p>

## Usage

1. Start WinWarden and accept the administrator prompt, or decline it to run
   in limited mode, where folders that need administrator rights are reported as
   unreadable.
2. On the Dashboard, choose **Start quick scan**, or open **Scan center** to pick a
   folder, a drive or a saved profile.
3. Open **Findings** to review results. Each one shows its rule, its evidence and
   what was not checked.
4. To free space, start with **Storage usage** on a drive, then look at **Storage &
   caches** and **Duplicates**. Tick the items you want gone and confirm the list.
5. Closing the window asks whether to keep the app in the notification area or quit
   it completely.

`WinWarden.exe --smoke-test` opens the interface with a throwaway database and
exits, which is useful to confirm an installation starts.

<p align="right">(<a href="#readme-top">back to top</a>)</p>

## Roadmap

- [x] File inventory, published indicators and evidence-graded findings
- [x] Quarantine, verified restore and journaled deletion
- [x] Passive network view with process mapping and offline map
- [x] Storage usage, duplicates, caches, dependency folders and uninstall leftovers
- [x] Read-only Windows health checks and click-to-run repairs
- [x] Windows installer with upgrade detection
- [ ] Code-signed installer, and an install test on a clean Windows machine
- [ ] Acceptance runs on real drives for the cleanup features
- [ ] Linux build of the interface and collectors
- [ ] Android version with a narrower scan scope
- [ ] A license for the project's own code

[PLAN.md](PLAN.md) holds the full milestone plan and its status.

<p align="right">(<a href="#readme-top">back to top</a>)</p>

## Contributing

Bug reports with steps to reproduce are the most useful contribution right now:
[open an issue](https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden/issues).

For code changes, read [AGENTS.md](AGENTS.md) first. It sets the architecture and
the rules for file actions, privacy and evidence that every change has to keep.

1. Branch from `main` (`feat/<short-name>` or `fix/<short-name>`).
2. Make one change per commit, using Conventional Commits (`feat:`, `fix:`, `docs:`).
3. Run the core tests, the desktop CTest suites and `tests/test_schema.py`.
4. Update `PLAN.md`, `CHANGELOG.md` and `docs/VERIFICATION.md` in the same branch.
5. Open a pull request; it merges after the Windows CI build passes.

<p align="right">(<a href="#readme-top">back to top</a>)</p>

## License

A license for WinWarden's own code has not been chosen yet, so all rights are
reserved by the author for now.

Third-party code and data keep their own licenses: adapted Zero Breach code
(Apache-2.0), indicator data (CC0) and optional detection rules (their own terms).
See [docs/ATTRIBUTION.md](docs/ATTRIBUTION.md) and
[docs/THIRD_PARTY.md](docs/THIRD_PARTY.md).

<p align="right">(<a href="#readme-top">back to top</a>)</p>

## Contact

Sheikh Muhammad Mujtaba:
[@Sheikh-Muhammad-Mujtaba](https://github.com/Sheikh-Muhammad-Mujtaba)

Project: <https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden>

<p align="right">(<a href="#readme-top">back to top</a>)</p>

## Acknowledgments

- [Zero Breach](https://github.com/interplains/zero-breach), the project this one
  started from
- [Lucide](https://lucide.dev/) icons and [IBM Plex Sans](https://github.com/IBM/plex)
- [Best-README-Template](https://github.com/othneildrew/Best-README-Template) for
  the structure of this file

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- MARKDOWN LINKS & IMAGES -->
[ci-badge]: https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden/actions/workflows/windows.yml/badge.svg
[ci-url]: https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden/actions/workflows/windows.yml
[release-badge]: https://img.shields.io/github/v/release/Sheikh-Muhammad-Mujtaba/WinWarden?include_prereleases&label=release
[release-url]: https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden/releases
[platform-badge]: https://img.shields.io/badge/Windows%2010%20%7C%2011-x64-0f766e
[status-badge]: https://img.shields.io/badge/status-development%20preview-b45309
[screenshot-dashboard]: docs/ui/readme-dashboard.png
[screenshot-storage]: docs/ui/readme-storage.png
