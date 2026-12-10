#include "app/database.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>
#include <QVariant>

namespace zeroday {
DatabaseStatus initialize_database(const QString& test_path) {
    const auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto path = test_path.isEmpty() ? QDir(root).filePath("zeroday.sqlite3") : test_path;
    if ((test_path.isEmpty() && root.isEmpty()) || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return {false, "Cannot create the local application-data directory", path};
    const auto name = "bootstrap-" + QUuid::createUuid().toString();
    DatabaseStatus result{false, {}, path};
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(path); db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        auto migrate = [&]() -> QString {
            if (!db.open()) return db.lastError().text();
            QSqlQuery query(db);
            if (!query.exec("PRAGMA foreign_keys=ON")) return query.lastError().text();
            if (!query.exec("PRAGMA user_version") || !query.next()) return "Cannot read schema version";
            const int version = query.value(0).toInt(); query.finish();
            if (version > 12) return "Database is newer than this application; migration refused";
            const QStringList migrations{"001_initial.sql", "002_reports.sql", "003_trust.sql", "004_jobs.sql", "005_hash_cache.sql",
                                         "006_notifications.sql", "007_cleanup_journal.sql", "008_schedules.sql", "009_watched_folders.sql", "010_maintenance_runs.sql", "011_maintenance_repairs.sql", "012_installed_apps.sql"};
            if (version > 0 && version < migrations.size()) {
                // Keep a copy of the old schema before upgrading; refuse to migrate without one.
                const auto backup = QString("%1.v%2-%3.bak").arg(path).arg(version)
                    .arg(QDateTime::currentDateTimeUtc().toString("yyyyMMddHHmmss"));
                if (!QFile::copy(path, backup)) return "Could not back up the database before upgrading it; nothing was changed";
                result.backup = backup;
            }
            if (!db.transaction()) return db.lastError().text();
            for (int next = version; next < migrations.size(); ++next) {
                QFile migration(":/storage/" + migrations[next]);
                if (!migration.open(QIODevice::ReadOnly)) { db.rollback(); return "Bundled schema unavailable"; }
                for (const auto& statement : QString::fromUtf8(migration.readAll()).split("-- statement-break", Qt::SkipEmptyParts)) {
                    if (!query.exec(statement.trimmed())) { const auto error = query.lastError().text(); db.rollback(); return error; }
                }
                if (!query.exec(QString("PRAGMA user_version=%1").arg(next + 1))) { const auto error = query.lastError().text(); db.rollback(); return error; }
            }
            if (!query.exec("UPDATE scans SET state='interrupted' WHERE state='running'")) { const auto error = query.lastError().text(); db.rollback(); return error; }
            // Jobs that were queued or running when the app last closed did not finish; say so.
            if (!query.exec("UPDATE jobs SET state='interrupted', message='Application closed before this check finished' "
                            "WHERE state IN ('queued','running')")) { const auto error = query.lastError().text(); db.rollback(); return error; }
            // A health check that was running when the app closed did not finish; say so.
            if (!query.exec("UPDATE maintenance_runs SET state='interrupted', finished_utc=strftime('%Y-%m-%dT%H:%M:%fZ','now'), "
                            "outcome='Application closed before this check finished' WHERE state='running'")) { const auto error = query.lastError().text(); db.rollback(); return error; }
            query.finish();
            if (!db.commit()) return db.lastError().text();
            return {};
        };
        result.message = migrate(); result.ready = result.message.isEmpty();
        if (result.ready) result.message = result.backup.isEmpty() ? QString("Local SQLite schema version 11 ready")
            : QString("Local SQLite schema upgraded to version 11; previous copy kept at %1").arg(result.backup);
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return result;
}
}
