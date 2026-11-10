#include "core/package_rules.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace zeroday::pkg {
namespace {

constexpr std::size_t kDecodeWindow = 240;       // bytes either side of an exec sink searched for a decoder
constexpr std::size_t kMaxHitsPerRule = 3;       // signals of one rule reported per file
constexpr std::size_t kHexIdentifierThreshold = 30;
constexpr std::size_t kBase64RunThreshold = 1500;
constexpr std::size_t kHexRunThreshold = 1024;
constexpr double kBase64EntropyThreshold = 4.5;
constexpr double kHexEntropyThreshold = 3.0;
constexpr int kMaxJsonDepth = 48;

bool is_alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_ident(char c) { return is_alnum(c) || c == '_' || c == '$'; }
bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool is_b64(char c) { return is_alnum(c) || c == '+' || c == '/'; }

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

// First occurrence of `token` in `text` at or after `from`; a token that starts with a letter or
// digit must not continue an identifier ("iex " does not match inside "regex ").
std::size_t find_token(std::string_view text, std::string_view token, std::size_t from = 0) {
    for (auto at = text.find(token, from); at != std::string_view::npos; at = text.find(token, at + 1)) {
        if (!is_alnum(token.front()) || at == 0 || !is_alnum(text[at - 1])) return at;
    }
    return std::string_view::npos;
}

std::string_view basename_of(std::string_view path) {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

Signal make_signal(std::string_view rule_id, Strength strength, std::string_view file, std::size_t offset,
                   std::string excerpt, std::string detail) {
    return {std::string(rule_id), strength, std::string(file), offset, std::move(excerpt), std::move(detail)};
}

// ---- Base64 and hex (display only) ----------------------------------------------------------

int b64_value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string decode_base64_bounded(std::string_view text, std::size_t max_output) {
    std::string out;
    unsigned buffer = 0;
    int bits = 0;
    for (const char c : text) {
        if (c == '=') break;
        const int value = b64_value(c);
        if (value < 0) return {};
        buffer = (buffer << 6) | static_cast<unsigned>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buffer >> bits) & 0xFFU));
            if (out.size() >= max_output) break;
        }
    }
    return out;
}

std::string decode_hex_bounded(std::string_view text, std::size_t max_output) {
    std::string out;
    for (std::size_t i = 0; i + 1 < text.size() && out.size() < max_output; i += 2) {
        const int hi = hex_value(text[i]), lo = hex_value(text[i + 1]);
        if (hi < 0 || lo < 0) return {};
        out.push_back(static_cast<char>(hi * 16 + lo));
    }
    return out;
}

double printable_ratio(std::string_view text) {
    if (text.empty()) return 0.0;
    std::size_t printable = 0;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if ((u >= 0x20 && u < 0x7F) || u == '\n' || u == '\r' || u == '\t') ++printable;
    }
    return static_cast<double>(printable) / static_cast<double>(text.size());
}

std::string sanitize(std::string_view text, std::size_t max_chars) {
    std::string out;
    for (const char c : text) {
        if (out.size() >= max_chars) { out += "..."; break; }
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7F) out.push_back(c);
        else if (u == '\n' || u == '\r' || u == '\t') { if (out.empty() || out.back() != ' ') out.push_back(' '); }
        else out.push_back('.');
    }
    return out;
}

bool looks_encoded(std::string_view text) {
    if (text.size() < 24) return false;
    return std::all_of(text.begin(), text.end(), [](char c) { return is_b64(c) || c == '='; });
}

std::string magic_note(std::string_view bytes) {
    if (bytes.size() >= 2 && bytes[0] == 'M' && bytes[1] == 'Z') return "binary data that starts like a Windows executable (MZ)";
    if (bytes.size() >= 4 && bytes.substr(0, 4) == "\x7f" "ELF") return "binary data that starts like an ELF executable";
    if (bytes.size() >= 2 && bytes[0] == 'P' && bytes[1] == 'K') return "binary data that starts like a ZIP archive";
    if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0x1F && static_cast<unsigned char>(bytes[1]) == 0x8B)
        return "binary data that starts like gzip";
    return "binary data";
}

// ---- Minimal JSON reader (package.json) ----------------------------------------------------------

struct Json {
    std::string_view s;
    std::size_t i{0};
    bool ok{true};

    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
    bool lit(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool string(std::string& out) {
        ws();
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        out.clear();
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                const char e = s[i + 1];
                i += 2;
                switch (e) {
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': out.push_back('\r'); break;
                case 'u': out.push_back('?'); i = std::min(i + 4, s.size()); break;
                default: out.push_back(e);
                }
            } else out.push_back(s[i++]);
        }
        if (i >= s.size()) { ok = false; return false; }
        ++i;
        return true;
    }
    void skip(int depth) {
        ws();
        if (i >= s.size() || depth > kMaxJsonDepth) { ok = false; return; }
        if (s[i] == '"') { std::string ignored; string(ignored); return; }
        if (s[i] == '{' || s[i] == '[') {
            const char close = s[i] == '{' ? '}' : ']';
            const bool object = close == '}';
            ++i;
            if (lit(close)) return;
            for (;;) {
                if (object) { std::string key; if (!string(key) || !lit(':')) { ok = false; return; } }
                skip(depth + 1);
                if (!ok) return;
                if (lit(',')) continue;
                if (!lit(close)) ok = false;
                return;
            }
        }
        while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']') ++i;  // number, true, false, null
    }
};

bool is_install_script_name(std::string_view name) { return name == "preinstall" || name == "install" || name == "postinstall"; }

// ---- Popular names -------------------------------------------------------------------------------

constexpr auto kPopularNpm = std::to_array<std::string_view>({
    "express", "react", "react-dom", "lodash", "axios", "chalk", "commander", "debug", "moment", "request", "async",
    "underscore", "bluebird", "webpack", "typescript", "eslint", "prettier", "jest", "mocha", "chai", "vue", "angular",
    "jquery", "bootstrap", "uuid", "dotenv", "yargs", "minimist", "glob", "rimraf", "mkdirp", "semver", "colors",
    "inquirer", "body-parser", "cors", "mongoose", "mysql", "redis", "socket.io", "next", "nuxt", "rxjs", "tslib",
    "classnames", "prop-types", "redux", "react-redux", "react-router", "styled-components", "moment-timezone",
    "date-fns", "cheerio", "puppeteer", "nodemon", "passport", "jsonwebtoken", "bcrypt", "bcryptjs", "helmet",
    "morgan", "cookie-parser", "multer", "nodemailer", "sequelize", "knex", "sqlite3", "fs-extra", "node-fetch", "got",
    "superagent", "shelljs", "cross-env", "concurrently", "husky", "lint-staged", "vite", "rollup", "esbuild",
    "tailwindcss", "postcss", "autoprefixer", "handlebars", "marked", "js-yaml", "ajv", "graphql", "apollo-server",
    "electron", "event-stream", "left-pad", "core-js", "regenerator-runtime", "openai", "firebase", "aws-sdk",
    "react-native", "three", "chart.js", "webpack-cli", "babel-loader", "css-loader", "style-loader", "ts-node",
    "tsup", "zod", "yaml", "ws", "pg", "sass", "ejs", "pug"});

constexpr auto kPopularPython = std::to_array<std::string_view>({
    "requests", "numpy", "pandas", "urllib3", "setuptools", "boto3", "botocore", "django", "flask", "pytest", "scipy",
    "matplotlib", "pillow", "cryptography", "pyyaml", "jinja2", "sqlalchemy", "beautifulsoup4", "colorama", "certifi",
    "idna", "six", "wheel", "tensorflow", "torch", "scikit-learn", "selenium", "lxml", "openpyxl", "fastapi",
    "pydantic", "click", "attrs", "packaging", "protobuf", "grpcio", "psycopg2", "celery", "gunicorn", "uvicorn",
    "paramiko", "tqdm", "aiohttp", "httpx", "python-dateutil", "pytz", "typing-extensions", "charset-normalizer",
    "pyjwt", "redis", "rich", "pip", "opencv-python"});

// Legitimate packages that happen to be one edit from a popular one.
constexpr auto kKnownNeighbours = std::to_array<std::string_view>({"preact", "reach", "mocha", "chalk", "pino", "pug", "ejs", "yamls"});

std::string normalise_name(Ecosystem ecosystem, std::string_view name) {
    auto out = lower(name);
    if (ecosystem == Ecosystem::python) std::replace(out.begin(), out.end(), '_', '-');
    return out;
}

} // namespace

// ---- Names -----------------------------------------------------------------------------------------

std::string_view ecosystem_name(Ecosystem ecosystem) {
    switch (ecosystem) {
    case Ecosystem::npm: return "npm";
    case Ecosystem::python: return "python";
    case Ecosystem::editor_extension: return "editor extension";
    }
    return "npm";
}

std::string_view strength_name(Strength strength) {
    switch (strength) {
    case Strength::weak: return "weak";
    case Strength::medium: return "medium";
    case Strength::strong: return "strong";
    }
    return "weak";
}

std::string_view severity_name(Severity severity) {
    switch (severity) {
    case Severity::none: return "none";
    case Severity::low: return "low";
    case Severity::medium: return "medium";
    case Severity::high: return "high";
    }
    return "none";
}

std::string_view rule_description(std::string_view id) {
    if (id == rule::ioc) return "The package name and version exactly match an entry in the offline known-malicious package list.";
    if (id == rule::install_exec) return "An install-time script (preinstall, install or postinstall) downloads, decodes or runs code with a command that is rarely needed to build a package.";
    if (id == rule::install_shell) return "An install-time script starts a shell or command interpreter. Some packages do this to build native code.";
    if (id == rule::decode_exec) return "Text is decoded (base64, hex, character codes, decompression) close to a call that executes it as code.";
    if (id == rule::sensitive_egress) return "One file refers to credentials, keys, browser or wallet data and also contains network or exfiltration endpoints.";
    if (id == rule::native_drop) return "Install-time code refers to downloading or writing an executable or library file.";
    if (id == rule::pth_exec) return "A Python .pth file runs an import line that executes, decodes or fetches code when Python starts.";
    if (id == rule::hex_identifiers) return "Many identifiers in the style of common JavaScript obfuscators (_0x1a2b). Minified or obfuscated code is also shipped by legitimate packages.";
    if (id == rule::encoded_literal) return "A very long encoded string literal. Legitimate bundles embed fonts, images and data this way.";
    if (id == rule::typosquat) return "The package name is one edit away from a popular package name. Many legitimate packages have similar names.";
    return {};
}

std::size_t popular_name_count() { return kPopularNpm.size() + kPopularPython.size(); }

std::size_t edit_distance(std::string_view a, std::string_view b) {
    const auto n = a.size(), m = b.size();
    std::vector<std::vector<std::size_t>> d(n + 1, std::vector<std::size_t>(m + 1, 0));
    for (std::size_t i = 0; i <= n; ++i) d[i][0] = i;
    for (std::size_t j = 0; j <= m; ++j) d[0][j] = j;
    for (std::size_t i = 1; i <= n; ++i) {
        for (std::size_t j = 1; j <= m; ++j) {
            const std::size_t cost = a[i - 1] == b[j - 1] ? 0 : 1;
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + cost});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
        }
    }
    return d[n][m];
}

std::optional<std::string> typosquat_of(Ecosystem ecosystem, std::string_view raw_name) {
    if (ecosystem == Ecosystem::editor_extension) return std::nullopt;
    if (raw_name.empty() || raw_name.front() == '@') return std::nullopt;  // scoped names belong to their scope's owner
    const auto name = normalise_name(ecosystem, raw_name);
    if (name.size() < 5) return std::nullopt;
    if (std::find(kKnownNeighbours.begin(), kKnownNeighbours.end(), name) != kKnownNeighbours.end()) return std::nullopt;
    const auto check = [&](const auto& list) -> std::optional<std::string> {
        if (std::find(list.begin(), list.end(), name) != list.end()) return std::nullopt;  // it is the popular package
        for (const auto popular : list) {
            if (popular.size() < 5) continue;
            const auto diff = name.size() > popular.size() ? name.size() - popular.size() : popular.size() - name.size();
            if (diff > 1) continue;
            if (edit_distance(name, popular) == 1) return std::string(popular);
        }
        return std::nullopt;
    };
    return ecosystem == Ecosystem::npm ? check(kPopularNpm) : check(kPopularPython);
}

// ---- Text helpers ----------------------------------------------------------------------------------

double shannon_entropy(std::string_view text) {
    if (text.empty()) return 0.0;
    std::array<std::size_t, 256> counts{};
    for (const char c : text) ++counts[static_cast<unsigned char>(c)];
    double entropy = 0.0;
    const auto total = static_cast<double>(text.size());
    for (const auto count : counts) {
        if (!count) continue;
        const double p = static_cast<double>(count) / total;
        entropy -= p * std::log2(p);
    }
    return entropy;
}

std::string excerpt_of(std::string_view text, std::size_t offset, std::size_t length, std::size_t max_chars) {
    if (offset >= text.size()) return {};
    const auto slice = text.substr(offset, std::min(length, text.size() - offset));
    return sanitize(slice, max_chars);
}

std::string decode_preview(std::string_view encoded, std::size_t max_output, int max_depth) {
    std::string clean;
    for (const char c : encoded) if (c != ' ' && c != '\n' && c != '\r' && c != '\t') clean.push_back(c);
    if (clean.size() < 8) return {};
    // Bound the work: only the head of the string is ever decoded.
    clean.resize(std::min(clean.size(), max_output * 2 + 8));
    const bool all_hex = std::all_of(clean.begin(), clean.end(), is_hex);
    std::string decoded;
    if (all_hex && clean.size() % 2 == 0) decoded = decode_hex_bounded(clean, max_output);
    if (decoded.empty()) decoded = decode_base64_bounded(clean, max_output);
    if (decoded.empty()) return {};
    if (printable_ratio(decoded) < 0.9) return magic_note(decoded) + " (" + std::to_string(decoded.size()) + " bytes decoded for this preview)";
    if (max_depth > 1 && looks_encoded(decoded)) {
        auto inner = decode_preview(decoded, max_output, max_depth - 1);
        if (!inner.empty()) return "two layers: " + inner;
    }
    return "\"" + sanitize(decoded, max_output) + "\"";
}

// ---- Files -----------------------------------------------------------------------------------------

FileKind classify_file(std::string_view file_name) {
    const auto name = lower(basename_of(file_name));
    if (name == "package.json") return FileKind::manifest;
    if (ends_with(name, ".d.ts") || ends_with(name, ".map")) return FileKind::other;
    for (const char* ext : {".js", ".cjs", ".mjs", ".jsx", ".ts", ".cts", ".mts"}) if (ends_with(name, ext)) return FileKind::javascript;
    if (ends_with(name, ".pth")) return FileKind::pth;
    if (ends_with(name, ".py")) return FileKind::python;
    if (ends_with(name, ".sh") || ends_with(name, ".bash")) return FileKind::shell;
    if (ends_with(name, ".ps1") || ends_with(name, ".psm1")) return FileKind::powershell;
    if (ends_with(name, ".bat") || ends_with(name, ".cmd")) return FileKind::batch;
    return FileKind::other;
}

bool is_scannable(std::string_view file_name) {
    const auto kind = classify_file(file_name);
    return kind != FileKind::other;
}

// ---- package.json ----------------------------------------------------------------------------------

Manifest parse_package_json(std::string_view text) {
    Manifest manifest;
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    Json json{text};
    if (!json.lit('{')) return manifest;
    if (json.lit('}')) { manifest.valid = true; return manifest; }
    for (;;) {
        std::string key;
        if (!json.string(key) || !json.lit(':')) return manifest;
        json.ws();
        if ((key == "name" || key == "version") && json.i < text.size() && text[json.i] == '"') {
            std::string value;
            if (!json.string(value)) return manifest;
            (key == "name" ? manifest.name : manifest.version) = value.substr(0, 214);
        } else if (key == "scripts" && json.i < text.size() && text[json.i] == '{') {
            ++json.i;
            if (!json.lit('}')) {
                for (;;) {
                    std::string script, command;
                    if (!json.string(script) || !json.lit(':')) return manifest;
                    json.ws();
                    if (json.i < text.size() && text[json.i] == '"') {
                        if (!json.string(command)) return manifest;
                        if (is_install_script_name(script)) manifest.install_scripts.emplace_back(script, command);
                    } else json.skip(0);
                    if (!json.ok) return manifest;
                    if (json.lit(',')) continue;
                    if (!json.lit('}')) return manifest;
                    break;
                }
            }
        } else {
            json.skip(0);
            if (!json.ok) return manifest;
        }
        if (json.lit(',')) continue;
        manifest.valid = json.lit('}');
        return manifest;
    }
}

std::optional<std::string> install_script_target(std::string_view command) {
    std::vector<std::string> words;
    std::string current;
    for (const char c : command) {
        if (c == ' ' || c == '\t') { if (!current.empty()) { words.push_back(current); current.clear(); } }
        else current.push_back(c);
    }
    if (!current.empty()) words.push_back(current);
    if (words.empty()) return std::nullopt;
    const auto runner = lower(words.front());
    const bool interpreter = runner == "node" || runner == "nodejs" || runner == "python" || runner == "python3" || runner == "py" ||
                             runner == "sh" || runner == "bash" || runner == "bun";
    std::string target;
    if (interpreter) {
        for (std::size_t i = 1; i < words.size(); ++i) {
            if (!words[i].empty() && words[i].front() == '-') continue;
            target = words[i];
            break;
        }
    } else if (classify_file(words.front()) != FileKind::other) target = words.front();
    while (target.size() > 1 && target[0] == '.' && (target[1] == '/' || target[1] == '\\')) target.erase(0, 2);
    std::replace(target.begin(), target.end(), '\\', '/');
    if (!target.empty() && (target.front() == '"' || target.front() == '\'')) target.erase(0, 1);
    if (!target.empty() && (target.back() == '"' || target.back() == '\'')) target.pop_back();
    if (target.empty() || classify_file(target) == FileKind::other) return std::nullopt;
    if (target.find("..") != std::string::npos || target.find(':') != std::string::npos || target.front() == '/') return std::nullopt;
    return target;
}

std::vector<Signal> scan_install_command(std::string_view script_name, std::string_view command, std::string_view file) {
    std::vector<Signal> out;
    const auto text = lower(command);
    static constexpr auto strong = std::to_array<std::string_view>({
        "curl ", "curl.exe", "wget ", "iwr ", "invoke-webrequest", "invoke-expression", "iex ", "iex(", "-encodedcommand", "| sh",
        "|sh", "| bash", "|bash", "node -e", "node --eval", "python -c", "python3 -c", "mshta", "certutil", "bitsadmin",
        "base64 -d", "base64 --decode", "eval $(", "nc -e"});
    static constexpr auto shells = std::to_array<std::string_view>({"bash -c", "sh -c", "cmd /c", "cmd.exe /c", "powershell"});
    std::string matched;
    for (const auto token : strong) {
        if (find_token(text, token) != std::string::npos) { matched = std::string(token); break; }
    }
    if (matched.empty()) {
        const auto ps = find_token(text, "powershell");
        if (ps != std::string::npos && (text.find(" -enc", ps) != std::string::npos || text.find(" -e ", ps) != std::string::npos))
            matched = "powershell with an encoded command";
    }
    const auto where = std::string(script_name) + " script";
    if (!matched.empty()) {
        out.push_back(make_signal(rule::install_exec, Strength::strong, file, 0, sanitize(command, 120),
                                  where + " contains \"" + matched + "\""));
    } else {
        for (const auto token : shells) {
            if (find_token(text, token) != std::string::npos) {
                out.push_back(make_signal(rule::install_shell, Strength::medium, file, 0, sanitize(command, 120),
                                          where + " starts a shell or interpreter (\"" + std::string(token) + "\")"));
                break;
            }
        }
    }
    static constexpr auto binaries = std::to_array<std::string_view>({".exe", ".dll", ".scr", ".msi", ".bat", ".ps1", ".node"});
    static constexpr auto fetch = std::to_array<std::string_view>({"curl", "wget", "iwr", "invoke-webrequest", "http://", "https://", "bitsadmin"});
    const auto has_any = [&](const auto& list) { return std::any_of(list.begin(), list.end(), [&](auto t) { return text.find(t) != std::string::npos; }); };
    if (has_any(binaries) && has_any(fetch))
        out.push_back(make_signal(rule::native_drop, Strength::medium, file, 0, sanitize(command, 120),
                                  where + " names an executable or library file together with a download"));
    return out;
}

// ---- Source text -----------------------------------------------------------------------------------

namespace {

void scan_decode_exec(std::string_view original, const std::string& text, FileKind kind, std::string_view file, std::vector<Signal>& out) {
    struct Sink { std::string_view token; bool capital_function; };
    std::vector<Sink> sinks;
    if (kind == FileKind::javascript) sinks = {{"eval(", false}, {"function(", true}, {"runinnewcontext(", false}, {"runinthiscontext(", false}, {"runincontext(", false}, {"new vm.script(", false}};
    else if (kind == FileKind::python) sinks = {{"exec(", false}, {"eval(", false}};
    else if (kind == FileKind::powershell) sinks = {{"iex ", false}, {"iex(", false}, {"invoke-expression", false}};
    else if (kind == FileKind::shell) sinks = {{"eval ", false}};
    else return;
    static constexpr auto decoders = std::to_array<std::string_view>({
        "atob(", "string.fromcharcode", "fromcharcode.apply", "zlib.", "inflatesync", "gunzipsync", "unzipsync", "b64decode",
        "marshal.loads", "bytes.fromhex", "codecs.decode", "unhexlify", "frombase64string", "base64 -d", "base64 --decode", "decompress("});
    std::size_t hits = 0;
    for (const auto& sink : sinks) {
        for (auto at = find_token(text, sink.token); at != std::string::npos && hits < kMaxHitsPerRule; at = find_token(text, sink.token, at + 1)) {
            if (sink.capital_function && (original[at] != 'F' || (at > 0 && (is_ident(original[at - 1]) || original[at - 1] == '.')))) continue;
            if ((kind == FileKind::python) && at > 0 && (is_ident(text[at - 1]) || text[at - 1] == '.')) continue;
            const auto begin = at > kDecodeWindow ? at - kDecodeWindow : 0;
            const auto end = std::min(text.size(), at + sink.token.size() + kDecodeWindow);
            const auto window = std::string_view(text).substr(begin, end - begin);
            std::string found;
            for (const auto decoder : decoders) {
                if (window.find(decoder) != std::string_view::npos) { found = std::string(decoder); break; }
            }
            if (found.empty()) {
                const auto buf = window.find("buffer.from(");
                if (buf != std::string_view::npos) {
                    const auto tail = window.substr(buf, 140);
                    if (tail.find("base64") != std::string_view::npos) found = "Buffer.from(..., base64)";
                    else if (tail.find("'hex'") != std::string_view::npos || tail.find("\"hex\"") != std::string_view::npos) found = "Buffer.from(..., hex)";
                }
            }
            if (found.empty()) continue;
            std::string sink_name(sink.token);
            if (sink_name.back() == '(') sink_name.pop_back();
            out.push_back(make_signal(rule::decode_exec, Strength::strong, file, at, excerpt_of(original, begin, std::min<std::size_t>(end - begin, 200)),
                                      "Executes with " + sink_name + " close to a decoder (" + found + ")"));
            ++hits;
        }
    }
}

void scan_sensitive_egress(std::string_view original, const std::string& text, std::string_view file, std::vector<Signal>& out) {
    static constexpr auto sensitive = std::to_array<std::string_view>({
        ".npmrc", ".ssh", "id_rsa", ".aws/credentials", ".aws\\credentials", ".git-credentials", "login data", "wallet.dat",
        "cookies.sqlite", "logins.json", "metamask", "exodus", "npm_token", "github_token", ".docker/config", "local state"});
    static constexpr auto egress = std::to_array<std::string_view>({
        "https.request", "http.request", "https.get", "xmlhttprequest", "net.connect", "net.socket", "dgram", "requests.post",
        "urllib.request", "urlopen(", "socket.socket", "api.telegram.org/bot", "pastebin.com", "transfer.sh", "webhook.site",
        "discord.com/api/webhooks", "discordapp.com/api/webhooks"});
    std::size_t at = std::string::npos;
    std::string_view what;
    for (const auto token : sensitive) {
        const auto found = text.find(token);
        if (found != std::string::npos && (at == std::string::npos || found < at)) { at = found; what = token; }
    }
    if (at == std::string::npos) return;
    std::string sink;
    for (const auto token : egress) {
        if (text.find(token) != std::string::npos) { sink = std::string(token); break; }
    }
    if (sink.empty()) {
        // A raw IP address in a URL is an egress endpoint too.
        for (auto h = text.find("://"); h != std::string::npos && sink.empty(); h = text.find("://", h + 3)) {
            std::size_t digits = 0, dots = 0;
            for (auto k = h + 3; k < text.size() && (text[k] == '.' || (text[k] >= '0' && text[k] <= '9')); ++k) { if (text[k] == '.') ++dots; else ++digits; }
            if (dots == 3 && digits >= 4) sink = "a URL with a raw IP address";
        }
    }
    if (sink.empty()) return;
    out.push_back(make_signal(rule::sensitive_egress, Strength::strong, file, at, excerpt_of(original, at, 120),
                              "Refers to \"" + std::string(what) + "\" and contains \"" + sink + "\" in the same file"));
}

void scan_obfuscation(std::string_view original, const std::string& text, std::string_view file, std::vector<Signal>& out) {
    // JavaScript obfuscator identifiers: _0x followed by hex digits.
    std::size_t count = 0, first = std::string::npos;
    for (auto at = text.find("_0x"); at != std::string::npos; at = text.find("_0x", at + 3)) {
        std::size_t k = at + 3, digits = 0;
        while (k < text.size() && is_hex(text[k])) { ++k; ++digits; }
        if (digits >= 4 && digits <= 6) { ++count; if (first == std::string::npos) first = at; }
    }
    if (count >= kHexIdentifierThreshold)
        out.push_back(make_signal(rule::hex_identifiers, Strength::weak, file, first, excerpt_of(original, first, 100),
                                  std::to_string(count) + " identifiers shaped like _0x1a2b"));
    // Long encoded literals: the longest base64-alphabet run and the longest hex run.
    std::size_t best_start = 0, best_len = 0, run_start = 0, run_len = 0, hex_start = 0, hex_len = 0, hex_run_start = 0, hex_run = 0;
    for (std::size_t i = 0; i <= original.size(); ++i) {
        const bool b64 = i < original.size() && (is_b64(original[i]) || (original[i] == '=' && run_len > 0));
        if (b64) { if (!run_len) run_start = i; ++run_len; }
        else { if (run_len > best_len) { best_len = run_len; best_start = run_start; } run_len = 0; }
        const bool hex = i < original.size() && is_hex(original[i]);
        if (hex) { if (!hex_run) hex_run_start = i; ++hex_run; }
        else { if (hex_run > hex_len) { hex_len = hex_run; hex_start = hex_run_start; } hex_run = 0; }
    }
    const auto embedded_asset = [&](std::size_t start) {
        const auto from = start > 80 ? start - 80 : 0;
        const auto before = text.substr(from, start - from);
        return before.find("sourcemappingurl") != std::string::npos || before.find("data:image/") != std::string::npos ||
               before.find("data:font") != std::string::npos || before.find("data:application/font") != std::string::npos ||
               before.find("data:audio/") != std::string::npos || before.find("data:application/wasm") != std::string::npos;
    };
    if (best_len >= kBase64RunThreshold && !embedded_asset(best_start)) {
        const auto run = original.substr(best_start, best_len);
        const auto entropy = shannon_entropy(run);
        if (entropy >= kBase64EntropyThreshold) {
            auto detail = std::to_string(best_len) + "-character encoded run, entropy " + std::to_string(entropy).substr(0, 4) + " bits per character";
            if (const auto preview = decode_preview(run); !preview.empty()) detail += "; decoded in memory for display only: " + preview;
            out.push_back(make_signal(rule::encoded_literal, Strength::weak, file, best_start, excerpt_of(original, best_start, 60), detail));
            return;
        }
    }
    if (hex_len >= kHexRunThreshold && !embedded_asset(hex_start) && shannon_entropy(original.substr(hex_start, hex_len)) >= kHexEntropyThreshold) {
        auto detail = std::to_string(hex_len) + "-character hexadecimal run";
        if (const auto preview = decode_preview(original.substr(hex_start, hex_len)); !preview.empty()) detail += "; decoded in memory for display only: " + preview;
        out.push_back(make_signal(rule::encoded_literal, Strength::weak, file, hex_start, excerpt_of(original, hex_start, 60), detail));
    }
}

void scan_native_drop(std::string_view original, const std::string& text, std::string_view file, std::vector<Signal>& out) {
    static constexpr auto binaries = std::to_array<std::string_view>({".exe", ".dll", ".scr", ".msi", ".bat", ".ps1"});
    static constexpr auto writers = std::to_array<std::string_view>({"writefile", "createwritestream", "curl", "wget", "invoke-webrequest", "urlretrieve", "download", "bitsadmin"});
    std::size_t at = std::string::npos;
    for (const auto token : binaries) {
        const auto found = text.find(token);
        if (found != std::string::npos && (at == std::string::npos || found < at)) at = found;
    }
    if (at == std::string::npos || text.find("http") == std::string::npos) return;
    for (const auto token : writers) {
        if (text.find(token) != std::string::npos) {
            out.push_back(make_signal(rule::native_drop, Strength::medium, file, at, excerpt_of(original, at > 60 ? at - 60 : 0, 140),
                                      "Install-time file names an executable and a download or write call (\"" + std::string(token) + "\")"));
            return;
        }
    }
}

void scan_pth(std::string_view original, std::string_view file, std::vector<Signal>& out) {
    std::size_t pos = 0, hits = 0;
    while (pos < original.size() && hits < kMaxHitsPerRule) {
        auto end = original.find('\n', pos);
        if (end == std::string_view::npos) end = original.size();
        const auto line = original.substr(pos, end - pos);
        if (line.rfind("import ", 0) == 0 || line.rfind("import\t", 0) == 0) {
            const auto low = lower(line);
            for (const auto token : {"exec(", "eval(", "base64", "subprocess", "urllib", "socket", "os.system", "__import__", "compile(", "marshal"}) {
                if (low.find(token) != std::string::npos) {
                    out.push_back(make_signal(rule::pth_exec, Strength::strong, file, pos, excerpt_of(original, pos, line.size()),
                                              "A .pth import line contains \"" + std::string(token) + "\" and runs when Python starts"));
                    ++hits;
                    break;
                }
            }
        }
        pos = end + 1;
    }
}

} // namespace

std::vector<Signal> scan_text(std::string_view relative_file, std::string_view text, bool install_time) {
    std::vector<Signal> out;
    const auto kind = classify_file(relative_file);
    if (kind == FileKind::manifest || kind == FileKind::other || text.empty()) return out;
    if (kind == FileKind::pth) { scan_pth(text, relative_file, out); return out; }
    const auto low = lower(text);
    scan_decode_exec(text, low, kind, relative_file, out);
    scan_sensitive_egress(text, low, relative_file, out);
    if (kind == FileKind::javascript || kind == FileKind::python) scan_obfuscation(text, low, relative_file, out);
    if (install_time) scan_native_drop(text, low, relative_file, out);
    return out;
}

// ---- IOC list ---------------------------------------------------------------------------------------

IocList parse_ioc_list(std::string_view text) {
    IocList list;
    list.synthetic = true;
    std::size_t line_number = 0, pos = 0;
    while (pos <= text.size()) {
        auto end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        auto line = text.substr(pos, end - pos);
        pos = end + 1;
        ++line_number;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        if (line.empty()) { if (end >= text.size()) break; continue; }
        if (line.front() == '#') {
            auto body = line.substr(1);
            while (!body.empty() && body.front() == ' ') body.remove_prefix(1);
            const auto colon = body.find(':');
            if (colon == std::string_view::npos) continue;
            const auto key = lower(body.substr(0, colon));
            auto value = body.substr(colon + 1);
            while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
            if (key == "as-of") list.as_of = std::string(value);
            else if (key == "source") list.source = std::string(value);
            else if (key == "license") list.license = std::string(value);
            else if (key == "synthetic") list.synthetic = lower(value) != "false";
            continue;
        }
        std::vector<std::string> fields;
        std::string current;
        for (const char c : line) {
            if (c == '|') { fields.push_back(current); current.clear(); } else current.push_back(c);
        }
        fields.push_back(current);
        if (fields.size() < 3 || fields[1].empty() || fields[2].empty()) {
            list.error = "Line " + std::to_string(line_number) + ": expected ecosystem|name|version|reference|note";
            return list;
        }
        IocEntry entry;
        if (fields[0] == "npm") entry.ecosystem = Ecosystem::npm;
        else if (fields[0] == "python") entry.ecosystem = Ecosystem::python;
        else if (fields[0] == "editor") entry.ecosystem = Ecosystem::editor_extension;
        else { list.error = "Line " + std::to_string(line_number) + ": unknown ecosystem \"" + fields[0] + "\""; return list; }
        entry.name = normalise_name(entry.ecosystem, fields[1]);
        entry.version = fields[2];
        if (fields.size() > 3) entry.reference = fields[3];
        if (fields.size() > 4) entry.note = fields[4];
        list.entries.push_back(std::move(entry));
        if (end >= text.size()) break;
    }
    return list;
}

const IocEntry* IocList::match(Ecosystem ecosystem, std::string_view name, std::string_view version) const {
    const auto wanted = normalise_name(ecosystem, name);
    for (const auto& entry : entries) {
        if (entry.ecosystem != ecosystem || entry.name != wanted) continue;
        if (entry.version == "*" || entry.version == version) return &entry;
    }
    return nullptr;
}

// ---- Classification -----------------------------------------------------------------------------------

Assessment assess(const std::vector<Signal>& all_signals, bool ioc_match) {
    Assessment result;
    std::set<std::string> strong, medium, weak;
    for (const auto& signal : all_signals) {
        (signal.strength == Strength::strong ? strong : signal.strength == Strength::medium ? medium : weak).insert(signal.rule);
    }
    result.strong = strong.size(); result.medium = medium.size(); result.weak = weak.size();
    if (ioc_match) {
        result.verdict = Verdict::known_malicious;
        result.severity = Severity::high;
        result.rule = std::string(rule::ioc);
        result.summary = "Exact package name and version match in the offline known-malicious package list.";
        return result;
    }
    const auto first_of = [&](Strength strength) {
        for (const auto& signal : all_signals) if (signal.strength == strength) return signal.rule;
        return std::string();
    };
    if (!strong.empty()) {
        result.verdict = Verdict::needs_review;
        result.severity = Severity::medium;
        result.rule = first_of(Strength::strong);
        result.summary = strong.size() > 1
            ? "Several strong signals fired (" + std::to_string(strong.size()) + " rules). Needs review; static signals do not prove the package is malicious."
            : "A strong signal fired. Needs review; a static signal does not prove the package is malicious.";
    } else if (!medium.empty()) {
        result.verdict = Verdict::needs_review;
        result.severity = Severity::medium;
        result.rule = first_of(Strength::medium);
        result.summary = "A signal worth a look fired. Needs review; it does not prove the package is malicious.";
    } else if (!weak.empty()) {
        result.verdict = Verdict::needs_review;
        result.severity = Severity::low;
        result.rule = first_of(Strength::weak);
        result.summary = "Only weak signals (obfuscation or naming). Minified or obfuscated code and similar names are common in legitimate packages.";
    }
    return result;
}

bool flows_to_findings(const Assessment& assessment) { return assessment.severity >= Severity::medium; }

} // namespace zeroday::pkg
