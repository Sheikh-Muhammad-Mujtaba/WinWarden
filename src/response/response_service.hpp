#pragma once
#include <QString>
#include <QVariantMap>
#include <atomic>
namespace zeroday {
// Test injection is explicit and never exposed to QML. Interrupted stages model
// process loss; recovery must preserve every surviving copy without auto-removal.
enum class ResponseFault { none, after_prepare, copy_write, copy_corrupt, after_copy, database_commit, after_source_removed, restore_write, rename_attempt };
QVariantMap performResponse(const QString& database, const QString& action, const QString& finding,
    const QString& confirmedPath, const QString& confirmedHash, const QString& destination,
    std::atomic_bool& cancelled, ResponseFault fault = ResponseFault::none);
QVariantMap deleteVaultCopy(const QString& database, const QString& entry, const QString& confirmedPath,
    const QString& confirmedHash, std::atomic_bool& cancelled, ResponseFault fault = ResponseFault::none);
QVariantList recoverResponses(const QString& database);
QVariantList quarantineEntries(const QString& database);
}
