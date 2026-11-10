#pragma once
#include <QString>
#include <string>
#include <vector>

// Registry backup, delete and restore for uninstalled-app leftover keys (PLAN.md §16,
// AGENTS.md "Registry changes"). A key is exported to a JSON backup in the app data
// folder, the file is read back and compared with a second live read, and only then
// is the key deleted in its exact registry view. Restore never overwrites an
// existing key. Eligibility comes from core/removal_policy (protected names, shapes).
namespace zeroday {

struct RegistryBackup {
    QString error;   // empty on success
    QString file;    // backup file path
    QString sha256;  // SHA-256 of the backup file bytes
    int keys = 0, values = 0;
};

// Empty when `path` names an eligible key; `testParents` are test-only roots.
QString registryKeyProblem(const QString& path, const std::vector<std::string>& testParents = {});
bool registryKeyExists(const QString& path);
// Writes `<folder>/<uuid>.json` and verifies it against a second live read.
RegistryBackup backupRegistryKey(const QString& path, const QString& folder, const std::vector<std::string>& testParents = {});
// Deletes the key only if it still equals the verified backup. Empty on success.
QString deleteRegistryKey(const QString& path, const QString& backupFile, const QString& backupSha256,
                          const std::vector<std::string>& testParents = {});
// Re-creates the key from a verified backup; refuses when the key exists. Empty on success.
QString restoreRegistryKey(const QString& backupFile, const QString& backupSha256);
// SHA-256 of a file's bytes, or empty.
QString fileSha256(const QString& path);

}  // namespace zeroday
