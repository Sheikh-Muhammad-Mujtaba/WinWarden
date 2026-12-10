.pragma library
function bytes(value) {
    var n = Number(value || 0), units = ["B", "KiB", "MiB", "GiB", "TiB"], i = 0;
    while (n >= 1024 && i < units.length - 1) { n /= 1024; ++i; }
    return (i ? n.toFixed(1) : n.toFixed(0)) + " " + units[i];
}
function count(n) { return Number(n || 0).toLocaleString(Qt.locale(), "f", 0); }
function duration(seconds) { return Math.floor(seconds / 60) + ":" + ("0" + Math.floor(seconds % 60)).slice(-2); }
// Locale.ShortFormat; QML enums are not visible inside a .pragma library script.
var kShortFormat = 1;
function date(value) { var d = new Date(value); return isNaN(d.getTime()) ? value || "" : d.toLocaleString(Qt.locale(), kShortFormat); }
function moduleName(configuration) { try { var c = JSON.parse(configuration); return c.root || c.rootPath || c.collector || c.module || "filesystem"; } catch (_) { return configuration || ""; } }

// Show Windows paths with backslashes (C:\Users) instead of Qt's internal forward slashes.
function nativePath(path) { var text = String(path || ""); return Qt.platform.os === "windows" && /^[A-Za-z]:[\\/]/.test(text) ? text.replace(/\//g, "\\") : text; }
// "1 folders" -> "1 folder": coverage units arrive as English plurals ending in "s".
function unit(n, plural) { return Number(n) === 1 && String(plural).endsWith("s") ? String(plural).slice(0, -1) : plural; }
