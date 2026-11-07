# Windows portable development package

Verified locally on 2026-11-07 after the 331 backend assertions, 448 responsive
page combinations, 18 response dialog combinations, 13 schema tests, independent
core build and QML lint passed. See VERIFICATION.md for scope and explicit skips.

Output folder:
dist/ZeroDayScanner-0.1.0-dev-windows-x64-20261107-230012

Archive:
dist/ZeroDayScanner-0.1.0-dev-windows-x64-20261107-230012.zip

Archive SHA-256:
dc71767050ac79de772cb264326987728fc7aca09bbc5496b19bf39eb7c4be6a

Size: 167.48 MiB unpacked, 66.62 MiB ZIP. The fresh folder includes the app,
YARA-X runtime, deployed Qt DLLs/QML/plugins, official MSVC redistributable,
documentation, third-party notices and Qt SDK SBOMs. No development test EXEs,
scan database, personal profile data or quarantine objects are packaged.

All 1,418 entries in manifest-sha256.json were checked against their file hashes.
The packaged EXE was launched from a different working directory with the normal
Windows platform using --smoke-test: exit 0, stderr 0 bytes, automatic exit after
rendering and disposable-database cleanup. No target scan ran. This is a test on
the development machine, not clean-VM, signing or public-release acceptance.

Keep the folder intact. Open zeroday_scanner.exe, select a folder/local drive,
or choose a separate registry/browser/host/pattern check. Network snapshots need
Refresh; geographic locations need a user-provided offline dataset. No check
starts merely because the app opens or a drive is detected.

This record is outside the archive so its archive checksum does not create a
self-reference. Regenerating a package produces a new timestamped output and
requires a new verification record.
