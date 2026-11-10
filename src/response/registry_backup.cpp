#include "response/registry_backup.hpp"

#include "core/removal_policy.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QObject>
#include <QUuid>
#include <algorithm>
#include <functional>
#include <optional>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
namespace {

constexpr int kMaxDepth = 32;
constexpr int kMaxKeys = 20000;
constexpr int kMaxValues = 100000;
constexpr qint64 kMaxBytes = 64LL * 1024 * 1024;
constexpr int kFormatVersion = 1;
const QString kFormat = QStringLiteral("zeroday.registry-backup");

struct RegValue {
    QString name;
    quint32 type = 0;
    QByteArray data;
};
struct RegNode {
    QString name;
    QList<RegValue> values;
    QList<RegNode> keys;
};

bool same(const RegNode& a, const RegNode& b) {
    if (a.name != b.name || a.values.size() != b.values.size() || a.keys.size() != b.keys.size()) return false;
    for (qsizetype i = 0; i < a.values.size(); ++i) {
        const auto& x = a.values[i];
        const auto& y = b.values[i];
        if (x.name != y.name || x.type != y.type || x.data != y.data) return false;
    }
    for (qsizetype i = 0; i < a.keys.size(); ++i)
        if (!same(a.keys[i], b.keys[i])) return false;
    return true;
}
struct Budget { int keys = 0, values = 0; qint64 bytes = 0; };

bool lessName(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; }

void sortNode(RegNode& node) {
    std::sort(node.values.begin(), node.values.end(), [](const RegValue& a, const RegValue& b) { return lessName(a.name, b.name); });
    std::sort(node.keys.begin(), node.keys.end(), [](const RegNode& a, const RegNode& b) { return lessName(a.name, b.name); });
    for (auto& key : node.keys) sortNode(key);
}

QJsonObject toJson(const RegNode& node) {
    QJsonArray values, keys;
    for (const auto& value : node.values)
        values.append(QJsonObject{{"name", value.name}, {"type", static_cast<qint64>(value.type)}, {"data", QString::fromLatin1(value.data.toBase64())}});
    for (const auto& key : node.keys) keys.append(toJson(key));
    return {{"name", node.name}, {"values", values}, {"keys", keys}};
}

bool fromJson(const QJsonObject& object, RegNode& node, int depth, Budget& budget) {
    if (depth > kMaxDepth || !object.value("name").isString() || !object.value("values").isArray() || !object.value("keys").isArray()) return false;
    if (++budget.keys > kMaxKeys) return false;
    node.name = object.value("name").toString();
    for (const auto& item : object.value("values").toArray()) {
        const auto value = item.toObject();
        if (!value.value("name").isString() || !value.value("type").isDouble() || !value.value("data").isString()) return false;
        const auto data = QByteArray::fromBase64(value.value("data").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (++budget.values > kMaxValues || (budget.bytes += data.size()) > kMaxBytes) return false;
        const auto type = value.value("type").toInteger(-1);
        if (type < 0 || type > 0xFFFF) return false;
        node.values.append({value.value("name").toString(), static_cast<quint32>(type), data});
    }
    for (const auto& item : object.value("keys").toArray()) {
        RegNode child;
        if (!item.isObject() || !fromJson(item.toObject(), child, depth + 1, budget)) return false;
        node.keys.append(std::move(child));
    }
    return true;
}

struct Parsed {
    QString error;
    QString path;
    RegNode tree;
};

Parsed readBackup(const QString& file, const QString& expectedSha) {
    Parsed parsed;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly)) { parsed.error = QObject::tr("The registry backup file cannot be read"); return parsed; }
    if (input.size() > kMaxBytes * 2) { parsed.error = QObject::tr("The registry backup file is too large"); return parsed; }
    const auto bytes = input.readAll();
    const auto sha = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    if (sha != expectedSha) { parsed.error = QObject::tr("The registry backup file changed since it was verified"); return parsed; }
    QJsonParseError jsonError{};
    const auto document = QJsonDocument::fromJson(bytes, &jsonError);
    const auto top = document.object();
    Budget budget;
    if (jsonError.error != QJsonParseError::NoError || top.value("format").toString() != kFormat || top.value("version").toInt() != kFormatVersion ||
        !top.value("path").isString() || !fromJson(top.value("tree").toObject(), parsed.tree, 0, budget)) {
        parsed.error = QObject::tr("The registry backup file is not a valid backup");
        return parsed;
    }
    parsed.path = top.value("path").toString();
    return parsed;
}

#ifdef Q_OS_WIN
struct Key {
    HKEY value = nullptr;
    Key() = default;
    explicit Key(HKEY key) : value(key) {}
    ~Key() { if (value) RegCloseKey(value); }
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
};

LPCWSTR wide(const QString& text) { return reinterpret_cast<LPCWSTR>(text.utf16()); }
QString winText(LONG code) { return QObject::tr("Windows error %1").arg(code); }

struct Location {
    HKEY hive = nullptr;
    REGSAM view = 0;
    QString subkey, parent, leaf, display;
};

std::optional<Location> locate(const QString& path, QString* error, const std::vector<std::string>* testParents) {
    std::string reason;
    const auto parsed = removal::parse_registry_path(path.toStdString(), &reason);
    if (!parsed) { if (error) *error = QString::fromStdString(reason); return std::nullopt; }
    if (testParents) {
        const auto problem = removal::registry_problem(*parsed, *testParents);
        if (!problem.empty()) { if (error) *error = QString::fromStdString(problem); return std::nullopt; }
    }
    Location location;
    location.hive = parsed->hive == removal::Hive::current_user ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    location.view = parsed->hive == removal::Hive::local_machine ? (parsed->view32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY) : 0;
    location.subkey = QString::fromStdString(parsed->subkey);
    const auto at = location.subkey.lastIndexOf(u'\\');
    location.parent = location.subkey.left(at);
    location.leaf = location.subkey.mid(at + 1);
    location.display = QString::fromStdString(removal::registry_display(*parsed));
    return location;
}

QString readNode(HKEY key, REGSAM view, RegNode& node, int depth, Budget& budget) {
    if (depth > kMaxDepth) return QObject::tr("The key is nested too deeply");
    if (++budget.keys > kMaxKeys) return QObject::tr("The key has too many subkeys");
    DWORD subkeys = 0, maxSubkey = 0, values = 0, maxName = 0, maxData = 0;
    auto status = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &subkeys, &maxSubkey, nullptr, &values, &maxName, &maxData, nullptr, nullptr);
    if (status != ERROR_SUCCESS) return QObject::tr("The key cannot be read (%1)").arg(winText(status));
    std::vector<wchar_t> name(maxName + 2);
    QByteArray data(static_cast<qsizetype>(maxData) + 2, '\0');
    for (DWORD i = 0; i < values; ++i) {
        DWORD nameLength = static_cast<DWORD>(name.size()), dataLength = static_cast<DWORD>(data.size()), type = 0;
        status = RegEnumValueW(key, i, name.data(), &nameLength, nullptr, &type, reinterpret_cast<LPBYTE>(data.data()), &dataLength);
        if (status == ERROR_NO_MORE_ITEMS) return QObject::tr("The key changed while it was read");
        if (status != ERROR_SUCCESS) return QObject::tr("A value cannot be read (%1)").arg(winText(status));
        if (type == REG_LINK) return QObject::tr("Registry links are never removed");
        if (++budget.values > kMaxValues || (budget.bytes += dataLength) > kMaxBytes) return QObject::tr("The key holds too much data to back up");
        node.values.append({QString::fromWCharArray(name.data(), static_cast<int>(nameLength)), type, data.left(static_cast<qsizetype>(dataLength))});
    }
    std::vector<wchar_t> child(maxSubkey + 2);
    for (DWORD i = 0; i < subkeys; ++i) {
        DWORD length = static_cast<DWORD>(child.size());
        status = RegEnumKeyExW(key, i, child.data(), &length, nullptr, nullptr, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) return QObject::tr("The key changed while it was read");
        if (status != ERROR_SUCCESS) return QObject::tr("A subkey cannot be listed (%1)").arg(winText(status));
        RegNode sub;
        sub.name = QString::fromWCharArray(child.data(), static_cast<int>(length));
        Key opened;
        status = RegOpenKeyExW(key, wide(sub.name), REG_OPTION_OPEN_LINK, KEY_READ | view, &opened.value);
        if (status != ERROR_SUCCESS) return QObject::tr("Subkey %1 cannot be opened (%2)").arg(sub.name, winText(status));
        const auto problem = readNode(opened.value, view, sub, depth + 1, budget);
        if (!problem.isEmpty()) return problem;
        node.keys.append(std::move(sub));
    }
    // A second count after reading catches keys that changed during the export.
    DWORD subkeysAfter = 0, valuesAfter = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &subkeysAfter, nullptr, nullptr, &valuesAfter, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS ||
        subkeysAfter != subkeys || valuesAfter != values)
        return QObject::tr("The key changed while it was read");
    return {};
}

QString readKey(const Location& location, RegNode& tree) {
    Key key;
    const auto status = RegOpenKeyExW(location.hive, wide(location.subkey), REG_OPTION_OPEN_LINK, KEY_READ | location.view, &key.value);
    if (status == ERROR_FILE_NOT_FOUND) return QObject::tr("The key no longer exists");
    if (status != ERROR_SUCCESS) return QObject::tr("The key cannot be opened (%1)").arg(winText(status));
    Budget budget;
    tree = {};
    tree.name = location.leaf;
    const auto problem = readNode(key.value, location.view, tree, 0, budget);
    if (problem.isEmpty()) sortNode(tree);
    return problem;
}

QString writeNode(HKEY parent, REGSAM view, const RegNode& node, bool top) {
    Key key;
    DWORD disposition = 0;
    const auto status = RegCreateKeyExW(parent, wide(node.name), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE | view, nullptr,
                                        &key.value, &disposition);
    if (status != ERROR_SUCCESS) return QObject::tr("Key %1 cannot be created (%2)").arg(node.name, winText(status));
    if (top && disposition != REG_CREATED_NEW_KEY) return QObject::tr("The key already exists; restore never overwrites it");
    for (const auto& value : node.values) {
        const auto set = RegSetValueExW(key.value, value.name.isEmpty() ? nullptr : wide(value.name), 0, value.type,
                                        reinterpret_cast<const BYTE*>(value.data.constData()), static_cast<DWORD>(value.data.size()));
        if (set != ERROR_SUCCESS) return QObject::tr("Value %1 cannot be written (%2)").arg(value.name, winText(set));
    }
    for (const auto& child : node.keys) {
        const auto problem = writeNode(key.value, view, child, false);
        if (!problem.isEmpty()) return problem;
    }
    return {};
}
#endif

}  // namespace

QString fileSha256(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if (!digest.addData(&file)) return {};
    return QString::fromLatin1(digest.result().toHex());
}

QString registryKeyProblem(const QString& path, const std::vector<std::string>& testParents) {
    std::string reason;
    const auto parsed = removal::parse_registry_path(path.toStdString(), &reason);
    if (!parsed) return QString::fromStdString(reason);
    return QString::fromStdString(removal::registry_problem(*parsed, testParents));
}

#ifdef Q_OS_WIN
bool registryKeyExists(const QString& path) {
    QString error;
    const auto location = locate(path, &error, nullptr);
    if (!location) return false;
    Key key;
    return RegOpenKeyExW(location->hive, wide(location->subkey), REG_OPTION_OPEN_LINK, KEY_READ | location->view, &key.value) == ERROR_SUCCESS;
}

RegistryBackup backupRegistryKey(const QString& path, const QString& folder, const std::vector<std::string>& testParents) {
    RegistryBackup result;
    const auto location = locate(path, &result.error, &testParents);
    if (!location) return result;
    RegNode tree;
    result.error = readKey(*location, tree);
    if (!result.error.isEmpty()) return result;
    if (!QDir().mkpath(folder)) { result.error = QObject::tr("The backup folder cannot be created"); return result; }
    const QJsonObject top{{"format", kFormat}, {"version", kFormatVersion}, {"path", location->display},
                          {"view", location->view == KEY_WOW64_32KEY ? "32-bit" : location->view == KEY_WOW64_64KEY ? "64-bit" : "default"},
                          {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"tree", toJson(tree)}};
    const auto bytes = QJsonDocument(top).toJson(QJsonDocument::Indented);
    result.file = QDir(folder).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
    QSaveFile output(result.file);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
        result.error = QObject::tr("The registry backup could not be written; the key was not touched");
        return result;
    }
    // Verify: read the file back and compare with a second live read of the key.
    result.sha256 = fileSha256(result.file);
    const auto parsed = readBackup(result.file, result.sha256);
    RegNode again;
    const auto reread = readKey(*location, again);
    if (result.sha256.isEmpty() || !parsed.error.isEmpty() || !reread.isEmpty() || !same(parsed.tree, tree) || !same(again, tree)) {
        result.error = QObject::tr("The registry backup could not be verified; the key was not touched");
        QFile::remove(result.file);
        result.file.clear();
        result.sha256.clear();
        return result;
    }
    const std::function<void(const RegNode&)> tally = [&](const RegNode& node) {
        ++result.keys;
        result.values += static_cast<int>(node.values.size());
        for (const auto& child : node.keys) tally(child);
    };
    tally(tree);
    return result;
}

QString deleteRegistryKey(const QString& path, const QString& backupFile, const QString& backupSha256,
                          const std::vector<std::string>& testParents) {
    QString error;
    const auto location = locate(path, &error, &testParents);
    if (!location) return error;
    const auto backup = readBackup(backupFile, backupSha256);
    if (!backup.error.isEmpty()) return backup.error;
    if (backup.path.compare(location->display, Qt::CaseInsensitive) != 0) return QObject::tr("The backup belongs to another key");
    RegNode live;
    error = readKey(*location, live);
    if (!error.isEmpty()) return error;
    if (!same(live, backup.tree)) return QObject::tr("The key changed after its backup was made; it was not deleted");
    Key parent;
    auto status = RegOpenKeyExW(location->hive, wide(location->parent), 0, KEY_READ | KEY_SET_VALUE | DELETE | location->view, &parent.value);
    if (status != ERROR_SUCCESS) return QObject::tr("The parent key cannot be opened for deletion (%1)").arg(winText(status));
    status = RegDeleteTreeW(parent.value, wide(location->leaf));
    if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND) return QObject::tr("The key could not be deleted (%1)").arg(winText(status));
    status = RegDeleteKeyExW(parent.value, wide(location->leaf), location->view, 0);
    if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND) return QObject::tr("The key could not be deleted (%1)").arg(winText(status));
    if (registryKeyExists(location->display)) return QObject::tr("The key still exists after deletion");
    return {};
}

QString restoreRegistryKey(const QString& backupFile, const QString& backupSha256) {
    const auto backup = readBackup(backupFile, backupSha256);
    if (!backup.error.isEmpty()) return backup.error;
    QString error;
    const auto location = locate(backup.path, &error, nullptr);
    if (!location) return error;
    if (registryKeyExists(backup.path)) return QObject::tr("The key already exists; restore never overwrites it");
    Key parent;
    const auto status = RegOpenKeyExW(location->hive, wide(location->parent), 0, KEY_READ | KEY_CREATE_SUB_KEY | location->view, &parent.value);
    if (status != ERROR_SUCCESS) return QObject::tr("The parent key cannot be opened (%1)").arg(winText(status));
    auto tree = backup.tree;
    tree.name = location->leaf;
    error = writeNode(parent.value, location->view, tree, true);
    if (!error.isEmpty()) return error;
    RegNode live;
    error = readKey(*location, live);
    if (!error.isEmpty()) return error;
    if (!same(live, tree)) return QObject::tr("The restored key differs from the backup; review it in Registry Editor");
    return {};
}
#else
bool registryKeyExists(const QString&) { return false; }
RegistryBackup backupRegistryKey(const QString&, const QString&, const std::vector<std::string>&) {
    return {QObject::tr("Registry backup is supported only on Windows"), {}, {}, 0, 0};
}
QString deleteRegistryKey(const QString&, const QString&, const QString&, const std::vector<std::string>&) {
    return QObject::tr("Registry removal is supported only on Windows");
}
QString restoreRegistryKey(const QString&, const QString&) { return QObject::tr("Registry restore is supported only on Windows"); }
#endif

}  // namespace zeroday
