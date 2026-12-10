#pragma once
#include <QString>

namespace zeroday {

// Windows draws the taskbar and notification area in its own light or dark mode, set
// separately from apps (Settings > Personalization > Colors, "default Windows mode").
// True when that surface is dark; elsewhere, when the system color scheme is dark.
[[nodiscard]] bool systemSurfaceIsDark();

// The window and tray icon that stays visible on that surface: the light-teal variant on
// dark taskbars, the deep-teal one on light taskbars.
[[nodiscard]] QString brandIconPath();

} // namespace zeroday
