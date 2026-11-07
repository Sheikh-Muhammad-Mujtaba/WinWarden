# YARA-X C API

Version 1.21.0 matches the pinned Zero Breach optional engine version.
Source: https://github.com/VirusTotal/yara-x/tree/v1.21.0
Release: https://github.com/VirusTotal/yara-x/releases/tag/v1.21.0

Official Windows MSVC x64 C API archive: 19,961,989 bytes.
SHA-256: f84b84113b43a1f3a0846395f90d099bf217e8ed2808712a7be66ce2a6ae7c2c
Runtime DLL: 22,239,744 bytes.
SHA-256: 8566a23d8df2bd76570caf36e5587e8bc8a1e6b32f84cf88f59d2b753bb8e4ab

The archive checksum was verified against the official GitHub release asset
metadata. The installer pins both archive and DLL checksums. The downloaded
development kit stays in ignored dependencies/yara-x/1.21.0; no Rust SDK is
needed to link the C API from C++. The native engine is a third-party parser
running in the background worker process, not a sandboxed service.

The upstream BSD 3-Clause license is retained in LICENSE. The separate research
rule licenses and author attribution remain in ../candiru. No malware samples
are included. Application code compiles only embedded rules with includes disabled.
