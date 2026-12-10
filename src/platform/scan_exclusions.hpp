#pragma once
#include "core/protected_locations.hpp"

namespace zeroday {

// The protected locations of this PC for space scans: the Windows folder, Program Files
// (all), ProgramData, per-user Programs and WindowsApps, and the install folder of each
// installed app in the uninstall registry. Install folders that are too broad (a drive
// root, the user profile or a folder that holds Desktop/Documents/Downloads) are ignored.
// Reads the registry only; nothing is changed.
protect::Exclusions systemScanExclusions();

} // namespace zeroday
