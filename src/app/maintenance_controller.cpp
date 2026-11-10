#include "app/maintenance_controller.hpp"

#include "platform/explorer.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>
#include <QUuid>
#include <algorithm>
#include <optional>

namespace zeroday {
namespace {

constexpr int kMaxShownLines = 2000;   // lines kept for the live view; the log file has all of them
constexpr int kInterpretLines = 600;   // newest tool lines used to read the result
constexpr int kHistoryRows = 50;

QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString nowIso() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
QString localText(const QString& iso) {
    if (iso.isEmpty()) return {};
    const auto time = QDateTime::fromString(iso, Qt::ISODateWithMs);
    return time.isValid() ? time.toLocalTime().toString(QStringLiteral("ddd d MMM yyyy, HH:mm:ss")) : iso;
}

struct Connection {
    QString name = uid();
    QSqlDatabase db;
    explicit Connection(const QString& path) : db(QSqlDatabase::addDatabase("QSQLITE", name)) {
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        if (db.open()) QSqlQuery(db).exec("PRAGMA foreign_keys=ON");
    }
    ~Connection() { db.close(); db = {}; QSqlDatabase::removeDatabase(name); }
};

QString commandTitle(const QString& key) {
    if (const auto id = maintenance::parse_command_id(key.toStdString()))
        return QString::fromUtf8(maintenance::command_info(*id).title.data(), static_cast<int>(maintenance::command_info(*id).title.size()));
    return key;
}

QString stateFor(maintenance::Outcome outcome) {
    switch (outcome) {
    case maintenance::Outcome::cancelled: return QStringLiteral("cancelled");
    case maintenance::Outcome::failed:
    case maintenance::Outcome::not_started: return QStringLiteral("failed");
    default: return QStringLiteral("finished");
    }
}

QString outcomeLabel(const QString& name) {
    if (name == QLatin1String("no_problems_reported")) return QObject::tr("No problems reported");
    if (name == QLatin1String("problems_reported")) return QObject::tr("Problems reported");
    if (name == QLatin1String("inconclusive")) return QObject::tr("No clear result");
    if (name == QLatin1String("cancelled")) return QObject::tr("Stopped");
    if (name == QLatin1String("not_started")) return QObject::tr("Did not start");
    if (name == QLatin1String("failed")) return QObject::tr("Did not finish");
    return name;
}

} // namespace

MaintenanceController::MaintenanceController(bool storageReady, QString database, bool elevated, QObject* parent)
    : QObject(parent), ready_(storageReady), elevated_(elevated), database_(std::move(database)) {
    resolver_ = systemLaunchSpec;
    drive_probe_ = [](const QString& letter) { return isFixedLocalDrive(letter); };
    running_probe_ = [] { return runningMaintenanceTools(); };
    status_ = tr("No check has been run in this session.");
    refreshDrives();
    reloadHistory();
}

MaintenanceController::~MaintenanceController() {
    cancel_ = true;
    if (thread_) {
        thread_->quit();
        thread_->wait(20'000);
    }
}

bool MaintenanceController::supported() const {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString MaintenanceController::blockedReason() const {
    if (!supported()) return tr("The Windows system health tools are only available on Windows.");
    if (!ready_) return tr("Local storage is unavailable, so health checks are disabled.");
    if (!elevated_) return tr("Limited mode: DISM, sfc and chkdsk need administrator rights, so the checks are disabled.");
    return {};
}

QVariantList MaintenanceController::commands() const {
    QVariantList list;
    for (const auto& info : maintenance::allowed_commands()) {
        list.append(QVariantMap{{"id", QString::fromUtf8(info.key.data(), static_cast<int>(info.key.size()))},
                                {"title", QString::fromUtf8(info.title.data(), static_cast<int>(info.title.size()))},
                                {"description", QString::fromUtf8(info.description.data(), static_cast<int>(info.description.size()))},
                                {"needsDrive", info.needs_drive}});
    }
    return list;
}

QString MaintenanceController::componentLogPath() const { return windowsComponentLogPath(); }
QString MaintenanceController::dismLogPath() const { return windowsDismLogPath(); }

QString MaintenanceController::logDirectory() const {
    if (!log_directory_.isEmpty()) return log_directory_;
    return QFileInfo(database_).absolutePath() + QStringLiteral("/maintenance-logs");
}

void MaintenanceController::refreshDrives() {
    const auto found = fixedLocalDrives();
    if (found == drives_) return;
    drives_ = found;
    emit drivesChanged();
}

void MaintenanceController::copyLog() const {
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(log_.join(QLatin1Char('\n')));
}

bool MaintenanceController::revealLog(const QString& path) const {
    // Only files inside the app's own log folder are ever shown.
    const auto folder = QDir::cleanPath(logDirectory());
    const auto file = QDir::cleanPath(path);
    if (!file.startsWith(folder + QLatin1Char('/'), Qt::CaseInsensitive)) return false;
    return revealInFileManager(path);
}

void MaintenanceController::adoptForTest(const QStringList& lines, const QVariantMap& lastResult, const QVariantList& history,
                                         int progress, bool runningNow) {
    log_ = lines;
    dropped_ = 0;
    last_result_ = lastResult;
    history_ = history;
    progress_ = progress;
    if (runningNow) {
        current_title_ = tr("Test check");
        current_command_ = QStringLiteral("sfc.exe /verifyonly");
    }
    emit logChanged();
    emit progressChanged();
    emit historyChanged();
    emit changed();
}

QVariantMap MaintenanceController::run(const QString& command, const QString& drive) {
    const auto refuse = [this](const QString& why) {
        status_ = why;
        emit changed();
        return QVariantMap{{"ok", false}, {"message", why}};
    };
    if (running()) return refuse(tr("A check is already running. Only one runs at a time."));
    if (const auto blocked = blockedReason(); !blocked.isEmpty()) return refuse(blocked);
    const auto resolved = maintenance::resolve_command(command.toStdString(), drive.toStdString());
    if (!resolved.command) return refuse(QString::fromStdString(resolved.problem));
    const auto cmd = *resolved.command;
    if (!cmd.drive.empty() && !drive_probe_(QString::fromStdString(cmd.drive)))
        return refuse(tr("%1: is not a local fixed drive, so it cannot be checked here.").arg(QString::fromStdString(cmd.drive)));
    if (const auto busy = running_probe_(); !busy.isEmpty())
        return refuse(tr("Another Windows maintenance tool is already running (%1). Wait for it to finish, then try again.").arg(busy.join(QStringLiteral(", "))));
    QString problem;
    const auto spec = resolver_(cmd, &problem);
    if (!spec) return refuse(problem.isEmpty() ? tr("The tool could not be located.") : problem);

    const auto runId = uid();
    const auto title = commandTitle(command) + (cmd.drive.empty() ? QString() : QStringLiteral(" (%1:)").arg(QString::fromStdString(cmd.drive)));
    const auto started = nowIso();
    const auto folder = logDirectory();
    const auto stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    auto logPath = QStringLiteral("%1/%2-%3%4.log").arg(folder, stamp, command, cmd.drive.empty() ? QString() : QStringLiteral("-") + QString::fromStdString(cmd.drive));
    if (!QDir().mkpath(folder)) return refuse(tr("The log folder could not be created, so the check was not started."));
    for (int n = 2; QFileInfo::exists(logPath); ++n)
        logPath = QStringLiteral("%1/%2-%3%4-%5.log").arg(folder, stamp, command, cmd.drive.empty() ? QString() : QStringLiteral("-") + QString::fromStdString(cmd.drive)).arg(n);
    if (ready_ && !insertRun(runId, command, QString::fromStdString(cmd.drive), started, logPath))
        return refuse(tr("The run could not be recorded, so the check was not started."));

    cancel_ = false;
    log_.clear();
    dropped_ = 0;
    progress_ = -1;
    last_result_.clear();
    current_title_ = title;
    current_command_ = QString::fromStdString(maintenance::command_text(cmd));
    current_log_ = logPath;
    status_ = tr("Running %1…").arg(title);
    emit logChanged();
    emit progressChanged();

    auto shared = std::make_shared<Shared>();
    const auto launch = *spec;
    const bool isElevated = elevated_;
    auto* worker = QThread::create([this, shared, cmd, launch, logPath, title, runId, started, isElevated] {
        QFile file(logPath);
        const bool logging = file.open(QIODevice::WriteOnly | QIODevice::Truncate);
        const auto write = [&](const QString& text) {
            if (logging) file.write((text + QLatin1Char('\n')).toUtf8());
        };
        write(QStringLiteral("ZeroDay Scanner system health check (read-only)"));
        write(QStringLiteral("Check: %1").arg(title));
        write(QStringLiteral("Command: %1").arg(QString::fromStdString(maintenance::command_text(cmd))));
        write(QStringLiteral("Program: %1").arg(QDir::toNativeSeparators(launch.executable)));
        write(QStringLiteral("Started (UTC): %1").arg(started));
        write(QStringLiteral("Administrator: %1").arg(isElevated ? QStringLiteral("yes") : QStringLiteral("no")));
        write(QStringLiteral("Progress lines are written to this file every 10 percent. The tool's output follows."));
        write(QString());

        std::vector<std::string> tail;
        int lastLoggedPercent = -1;
        const auto push = [&](const QString& line, int percent) {
            QMutexLocker lock(&shared->mutex);
            if (!line.isEmpty()) shared->lines << line;
            if (percent >= 0) shared->progress = percent;
            if (!shared->posted) {
                shared->posted = true;
                QMetaObject::invokeMethod(this, [this, shared] { flush(shared); }, Qt::QueuedConnection);
            }
        };
        ProcessSinks sinks;
        sinks.line = [&](const std::string& line) {
            tail.push_back(line);
            if (static_cast<int>(tail.size()) > kInterpretLines + 100) tail.erase(tail.begin(), tail.begin() + 100);
            const auto text = QString::fromStdString(line);
            write(text);
            push(text, -1);
        };
        sinks.progress = [&](int percent, const std::string& line) {
            if (percent == 100 || percent == 0 || percent / 10 != lastLoggedPercent / 10 || lastLoggedPercent < 0) {
                write(QString::fromStdString(line));
                lastLoggedPercent = percent;
            }
            push({}, percent);
        };
        const auto run = runProcess(launch, cancel_, sinks);

        std::vector<std::string> recent(tail.size() > static_cast<std::size_t>(kInterpretLines) ? tail.end() - kInterpretLines : tail.begin(), tail.end());
        Finished result;
        result.key = cmd.key;
        result.drive = cmd.drive;
        result.log_path = logPath;
        result.timed_out = run.timed_out;
        if (run.started) result.exit_code = run.exit_code;
        auto reading = maintenance::interpret_result(cmd.id, result.exit_code, run.cancelled, recent);
        if (run.timed_out || run.output_limit) {
            reading.outcome = maintenance::Outcome::failed;
            reading.text = run.timed_out ? "The check was stopped after the time limit, so there is no result."
                                         : "The tool printed more output than this app keeps, so it was stopped and there is no result.";
        }
        if (!run.started) {
            reading.outcome = maintenance::Outcome::not_started;
            reading.text = "The tool did not start: " + run.start_error.toStdString() + " Nothing on this computer was changed.";
        }
        result.outcome = reading.outcome;
        result.text = reading.text;
        result.outcome_name = std::string(maintenance::outcome_name(reading.outcome));
        write(QString());
        write(QStringLiteral("Finished (UTC): %1").arg(nowIso()));
        if (run.started) write(QStringLiteral("Exit code: %1").arg(run.exit_code));
        write(QStringLiteral("Output encoding: %1").arg(run.utf16 ? QStringLiteral("UTF-16") : QStringLiteral("UTF-8 or OEM code page")));
        write(QStringLiteral("Result as read by ZeroDay Scanner: %1").arg(QString::fromStdString(result.text)));
        if (logging) file.close();
        QMetaObject::invokeMethod(this, [this, shared, runId, title, result] {
            flush(shared);
            finishRun(runId, title, result);
        }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] {
        thread_ = nullptr;
        worker->deleteLater();
        emit changed();
    });
    emit changed();
    worker->start();
    return {{"ok", true}, {"message", tr("Started %1.").arg(title)}};
}

void MaintenanceController::cancel() {
    if (!running()) return;
    cancel_ = true;
    status_ = tr("Stopping… The check is read-only, so stopping it does not change Windows.");
    emit changed();
}

void MaintenanceController::flush(const std::shared_ptr<Shared>& shared) {
    QStringList lines;
    int percent = -1;
    {
        QMutexLocker lock(&shared->mutex);
        lines.swap(shared->lines);
        percent = shared->progress;
        shared->posted = false;
    }
    if (percent >= 0 && percent != progress_) {
        progress_ = percent;
        emit progressChanged();
    }
    if (!lines.isEmpty()) appendLines(lines);
}

void MaintenanceController::appendLines(const QStringList& lines) {
    log_ += lines;
    if (log_.size() > kMaxShownLines) {
        const auto extra = static_cast<int>(log_.size()) - kMaxShownLines;
        log_.erase(log_.begin(), log_.begin() + extra);
        dropped_ += extra;
    }
    emit logChanged();
}

void MaintenanceController::finishRun(const QString& runId, const QString& title, const Finished& result) {
    updateRun(runId, stateFor(result.outcome), result);
    const auto outcomeText = outcomeLabel(QString::fromStdString(result.outcome_name));
    last_result_ = QVariantMap{{"title", title},
                               {"outcome", QString::fromStdString(result.outcome_name)},
                               {"outcomeLabel", outcomeText},
                               {"text", QString::fromStdString(result.text)},
                               {"exitCode", result.exit_code ? QVariant(static_cast<qulonglong>(*result.exit_code)) : QVariant()},
                               {"logPath", result.log_path}};
    if (result.outcome != maintenance::Outcome::cancelled && result.outcome != maintenance::Outcome::not_started && progress_ < 100 &&
        result.outcome != maintenance::Outcome::failed)
        progress_ = 100;
    status_ = QStringLiteral("%1: %2").arg(title, outcomeText);
    emit progressChanged();
    emit changed();
    reloadHistory();
    if (result.outcome != maintenance::Outcome::cancelled)
        emit finished(title, static_cast<int>(result.outcome), QString::fromStdString(result.text));
}

bool MaintenanceController::insertRun(const QString& id, const QString& key, const QString& drive, const QString& started, const QString& logPath) {
    Connection connection(database_);
    if (!connection.db.isOpen()) return false;
    QSqlQuery query(connection.db);
    if (!query.prepare("INSERT INTO maintenance_runs(id,command_id,drive,started_utc,state,log_path) VALUES(?,?,?,?,'running',?)")) return false;
    query.addBindValue(id);
    query.addBindValue(key);
    query.addBindValue(drive.isEmpty() ? QVariant() : QVariant(drive));
    query.addBindValue(started);
    query.addBindValue(logPath);
    return query.exec();
}

void MaintenanceController::updateRun(const QString& id, const QString& state, const Finished& result) {
    if (!ready_) return;
    Connection connection(database_);
    if (!connection.db.isOpen()) return;
    QSqlQuery query(connection.db);
    if (!query.prepare("UPDATE maintenance_runs SET finished_utc=?, state=?, exit_code=?, outcome_kind=?, outcome=? WHERE id=?")) return;
    query.addBindValue(nowIso());
    query.addBindValue(state);
    query.addBindValue(result.exit_code ? QVariant(static_cast<qlonglong>(*result.exit_code)) : QVariant());
    query.addBindValue(QString::fromStdString(result.outcome_name));
    query.addBindValue(QString::fromStdString(result.text).left(1000));
    query.addBindValue(id);
    query.exec();
}

void MaintenanceController::reloadHistory() {
    history_.clear();
    if (ready_ && QFileInfo::exists(database_)) {
        Connection connection(database_);
        if (connection.db.isOpen()) {
            QSqlQuery query(connection.db);
            if (query.prepare("SELECT id,command_id,drive,started_utc,finished_utc,state,exit_code,outcome_kind,outcome,log_path "
                              "FROM maintenance_runs ORDER BY started_utc DESC LIMIT ?")) {
                query.addBindValue(kHistoryRows);
                if (query.exec()) {
                    while (query.next()) {
                        const auto key = query.value(1).toString();
                        const auto drive = query.value(2).toString();
                        const auto kind = query.value(7).toString();
                        const auto state = query.value(5).toString();
                        history_.append(QVariantMap{
                            {"id", query.value(0).toString()},
                            {"command", key},
                            {"title", commandTitle(key) + (drive.isEmpty() ? QString() : QStringLiteral(" (%1:)").arg(drive))},
                            {"started", localText(query.value(3).toString())},
                            {"finished", localText(query.value(4).toString())},
                            {"state", state},
                            {"exitCode", query.value(6)},
                            {"outcome", kind},
                            {"outcomeLabel", kind.isEmpty() ? (state == QLatin1String("interrupted") ? tr("Interrupted") : tr("Running")) : outcomeLabel(kind)},
                            {"text", query.value(8).toString()},
                            {"logPath", query.value(9).toString()}});
                    }
                }
            }
        }
    }
    emit historyChanged();
}

} // namespace zeroday
