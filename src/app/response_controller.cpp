#include "app/response_controller.hpp"
#include "response/response_service.hpp"
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>
namespace zeroday {
namespace {
struct Db {
    QString name = QUuid::createUuid().toString(); QSqlDatabase value = QSqlDatabase::addDatabase("QSQLITE", name);
    explicit Db(const QString& path) { value.setDatabaseName(path); value.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000"); value.open(); }
    ~Db() { value.close(); value = {}; QSqlDatabase::removeDatabase(name); }
};
}
ResponseController::ResponseController(bool ready, QString database, QObject* parent)
    : QObject(parent), database_(std::move(database)), ready_(ready) {
    if (ready_) QTimer::singleShot(0, this, &ResponseController::refresh);
}
ResponseController::~ResponseController() { cancelled_ = true; if (thread_) thread_->wait(); }
bool ResponseController::supported() const {
#ifdef Q_OS_WIN
    return ready_;
#else
    return false;
#endif
}
bool ResponseController::selectAction(const QString& finding, const QString& action) {
    if (!supported() || busy_) return false;
    if (action != "quarantine" && action != "restore" && action != "permanent_delete") return false;
    Db db(database_); QSqlQuery q(db.value);
    q.prepare("SELECT o.observed_path,o.sha256 FROM findings f JOIN file_observations o ON f.file_observation_id=o.id WHERE f.id=? AND f.artifact_kind='local_file' AND o.hash_state='complete'");
    q.addBindValue(finding);
    if (!q.exec() || !q.next()) { status_ = "This record is not an eligible saved local-file finding."; emit changed(); return false; }
    selection_ = {{"id", finding}, {"action", action}, {"path", q.value(0)}, {"sha256", q.value(1)}};
    emit changed(); return true;
}
bool ResponseController::selectVaultDelete(const QString& entry) {
    if (!supported() || busy_) return false;
    Db db(database_); QSqlQuery q(db.value);
    q.prepare("SELECT original_path,sha256 FROM quarantine_entries WHERE id=? AND state IN ('stored','restored')");
    q.addBindValue(entry);
    if (!q.exec() || !q.next()) { status_ = "This vault entry is not eligible for deletion."; emit changed(); return false; }
    selection_ = {{"id", entry}, {"action", "delete_vault"}, {"path", q.value(0)}, {"sha256", q.value(1)}};
    emit changed(); return true;
}
void ResponseController::refresh() { if (ready_ && !busy_) work(true); }
void ResponseController::execute(const QString& path, const QString& sha256, const QUrl& destination) {
    if (!supported() || busy_ || selection_.isEmpty()) return;
    if (path != selection_.value("path") || sha256 != selection_.value("sha256")) { status_ = "Selected confirmation changed; review the file again."; emit changed(); return; }
    if (selection_.value("action") == "restore" && !destination.isLocalFile()) { status_ = "Choose a new local restore destination."; emit changed(); return; }
    work(false, path, sha256, destination.toLocalFile());
}
void ResponseController::work(bool recovery, const QString& path, const QString& hash, const QString& destination) {
    const auto selection = selection_;
    busy_ = true; cancelled_ = false;
    status_ = recovery ? "Checking response journal…" : "Verifying selected file and response…"; emit changed();
    auto* worker = QThread::create([this, recovery, selection, path, hash, destination] {
        QString status; bool ok = false;
        if (recovery) {
            const auto results = recoverResponses(database_);
            status = results.isEmpty() ? "Response journal checked. File actions require explicit confirmation." :
                QString("%1 interrupted actions require review. No files were automatically removed or restored.").arg(results.size());
        } else {
            const auto result = selection.value("action") == "delete_vault"
                ? deleteVaultCopy(database_, selection.value("id").toString(), path, hash, cancelled_)
                : performResponse(database_, selection.value("action").toString(), selection.value("id").toString(), path, hash, destination, cancelled_);
            ok = result.value("ok").toBool();
            status = result.value("message").toString();
        }
        const auto entries = quarantineEntries(database_);
        QVariantList journal;
        {
            Db db(database_); QSqlQuery q(db.value);
            if (q.exec("SELECT id,action,state,updated_utc,detail FROM action_journal ORDER BY updated_utc DESC LIMIT 200"))
                while (q.next()) journal.append(QVariantMap{{"id", q.value(0)}, {"action", q.value(1)}, {"state", q.value(2)}, {"updated", q.value(3)}, {"detail", q.value(4)}});
            else status += " Journal read failed: " + q.lastError().text();
        }
        QMetaObject::invokeMethod(this, [this, entries, journal, status, recovery, ok] { entries_ = entries; journal_ = journal; status_ = status; emit changed(); if (!recovery) emit operationFinished(ok, status); }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { busy_ = false; thread_ = nullptr; worker->deleteLater(); emit changed(); });
    worker->start();
}
}
