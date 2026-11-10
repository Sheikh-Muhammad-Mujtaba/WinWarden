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

QString view(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<int>(text.size())); }

QString commandTitle(const QString& key) {
    if (const auto id = maintenance::parse_any_command_id(key.toStdString())) return view(maintenance::command_info(*id).title);
    return key;
}

QVariantMap commandEntry(const maintenance::CommandInfo& info) {
    return QVariantMap{{"id", view(info.key)},
                       {"title", view(info.title)},
                       {"description", view(info.description)},
                       {"needsDrive", info.needs_drive},
                       {"changesSystem", info.changes_system},
                       {"contactsWindowsUpdate", info.contacts_windows_update},
                       {"stopNote", QString::fromStdString(maintenance::stop_explanation(info.id))}};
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
    if (name == QLatin1String("repairs_reported")) return QObject::tr("Repairs reported");
    if (name == QLatin1String("not_repaired")) return QObject::tr("Not repaired");
    if (name == QLatin1String("scheduled_at_restart")) return QObject::tr("Scheduled for restart");
    return name;
}

} // namespace

MaintenanceController::MaintenanceController(bool storageReady, QString database, bool elevated, QObject* parent)
    : QObject(parent), ready_(storageReady), elevated_(elevated), database_(std::move(database)) {
    resolver_ = systemLaunchSpec;
    drive_probe_ = [](const QString& letter) { return isFixedLocalDrive(letter); };
    running_probe_ = [] { return runningMaintenanceTools(); };
    system_drive_probe_ = [] { return systemDriveLetter(); };
    source_probe_ = [](const QString& kind, const QString& path) { return repairSourceProblem(kind, path); };
    status_ = tr("No check has been run in this session.");
    refreshDrives();
    reloadHistory();
}

MaintenanceController::~MaintenanceController() {
    // A check is stopped. A repair is never ended by the app closing: the runner stops watching and
    // the tool keeps running; its row is marked interrupted at the next start.
    if (current_repair_) abandon_ = true;
    else cancel_ = true;
    if (thread_) {
        thread_->quit();
        thread_->wait(20'000);
    }
}

bool MaintenanceController::canStop() const {
    if (!running()) return false;
    switch (maintenance::stop_policy(current_id_)) {
    case maintenance::StopPolicy::always: return true;
    case maintenance::StopPolicy::until_work_starts: return !work_started_shown_;
    case maintenance::StopPolicy::never: return false;
    }
    return false;
}

QString MaintenanceController::stopNote() const {
    if (!running()) return {};
    if (maintenance::stop_policy(current_id_) == maintenance::StopPolicy::until_work_starts && work_started_shown_)
        return tr("chkdsk has started checking the drive, so it cannot be safely stopped now. Let it finish.");
    return QString::fromStdString(maintenance::stop_explanation(current_id_));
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
    if (!elevated_) return tr("Limited mode: DISM, sfc and chkdsk need administrator rights, so the checks and repairs are disabled.");
    return {};
}

QVariantList MaintenanceController::commands() const {
    QVariantList list;
    for (const auto& info : maintenance::allowed_commands()) list.append(commandEntry(info));
    return list;
}

QVariantList MaintenanceController::repairs() const {
    QVariantList list;
    for (const auto& info : maintenance::repair_commands()) list.append(commandEntry(info));
    return list;
}

QString MaintenanceController::pathFromUrl(const QUrl& url) const {
    return url.isLocalFile() ? QDir::toNativeSeparators(url.toLocalFile()) : QString();
}

QVariantMap MaintenanceController::wizard() const {
    QVariantList steps;
    for (const auto& s : wizard_.steps()) {
        const auto command = maintenance::wizard_command(s.step);
        const auto outcome = s.outcome ? QString::fromStdString(std::string(maintenance::outcome_name(*s.outcome))) : QString();
        QString text;
        if (command) {
            if (maintenance::is_repair(*command)) {
                if (const auto r = maintenance::resolve_repair(maintenance::command_info(*command).key, {}); r.command)
                    text = QString::fromStdString(maintenance::command_text(*r.command));
            } else if (const auto r = maintenance::resolve_command(maintenance::command_info(*command).key, {}); r.command) {
                text = QString::fromStdString(maintenance::command_text(*r.command));
            }
        }
        steps.append(QVariantMap{{"id", view(maintenance::wizard_step_name(s.step))},
                                 {"command", command ? view(maintenance::command_info(*command).key) : QString()},
                                 {"title", command ? view(maintenance::command_info(*command).title) : tr("Summary")},
                                 {"commandText", text},
                                 {"repair", command ? maintenance::is_repair(*command) : false},
                                 {"state", view(maintenance::step_state_name(s.state))},
                                 {"outcome", outcome},
                                 {"outcomeLabel", outcome.isEmpty() ? QString() : outcomeLabel(outcome)},
                                 {"note", QString::fromStdString(s.note)}});
    }
    QStringList summary;
    if (wizard_.finished())
        for (const auto& line : wizard_.summary_lines()) summary << QString::fromStdString(line);
    const auto current = wizard_.current();
    const auto currentCommand = maintenance::wizard_command(current);
    return QVariantMap{{"active", wizard_.active()},
                       {"finished", wizard_.finished()},
                       {"current", view(maintenance::wizard_step_name(current))},
                       {"currentCommand", currentCommand ? view(maintenance::command_info(*currentCommand).key) : QString()},
                       {"currentIsRepair", currentCommand ? maintenance::is_repair(*currentCommand) : false},
                       {"currentState", view(maintenance::step_state_name(wizard_.status(current).state))},
                       {"canSkip", wizard_.can_skip()},
                       {"restartSuggested", wizard_.finished() && wizard_.restart_suggested()},
                       {"steps", steps},
                       {"summary", summary}};
}

void MaintenanceController::wizardStart() {
    if (running() && wizard_.active()) return;
    wizard_.start();
    emit wizardChanged();
}

bool MaintenanceController::wizardSkip() {
    if (running()) return false;
    const bool ok = wizard_.skip();
    if (ok) emit wizardChanged();
    return ok;
}

void MaintenanceController::wizardClose() {
    if (running() && wizard_.status(wizard_.current()).state == maintenance::StepState::running) return;
    wizard_.reset();
    emit wizardChanged();
}

QVariantMap MaintenanceController::wizardRunCheck() {
    const auto command = maintenance::wizard_command(wizard_.current());
    if (!wizard_.active() || !command || maintenance::is_repair(*command))
        return refuse(tr("The current wizard step is not a read-only check."));
    return runCheck(view(maintenance::command_info(*command).key), {}, true);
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

QVariantMap MaintenanceController::refuse(const QString& why) {
    status_ = why;
    emit changed();
    return QVariantMap{{"ok", false}, {"message", why}};
}

QVariantMap MaintenanceController::run(const QString& command, const QString& drive) { return runCheck(command, drive, false); }

QVariantMap MaintenanceController::runCheck(const QString& command, const QString& drive, bool wizardStep) {
    if (running()) return refuse(tr("A tool is already running. Only one runs at a time."));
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
    LaunchPlan plan;
    plan.wizard = wizardStep;
    return launch(cmd, *spec, plan);
}

MaintenanceController::Prepared MaintenanceController::prepareRepair(const QVariantMap& request) const {
    Prepared prepared;
    const auto kindName = request.value(QStringLiteral("sourceKind"), QStringLiteral("none")).toString();
    const auto kind = maintenance::parse_source_kind(kindName.toStdString());
    if (!kind) {
        prepared.problem = tr("Unknown repair source type.");
        return prepared;
    }
    maintenance::RepairSource source;
    source.kind = *kind;
    if (*kind != maintenance::SourceKind::none) {
        source.path = QDir::toNativeSeparators(request.value(QStringLiteral("sourcePath")).toString()).toStdString();
        source.index = *kind == maintenance::SourceKind::folder ? 0 : request.value(QStringLiteral("sourceIndex")).toInt();
    }
    const auto resolved = maintenance::resolve_repair(request.value(QStringLiteral("command")).toString().toStdString(),
                                                      request.value(QStringLiteral("drive")).toString().toStdString(), source);
    if (!resolved.command) {
        prepared.problem = QString::fromStdString(resolved.problem);
        return prepared;
    }
    const auto& cmd = *resolved.command;
    if (!cmd.drive.empty() && !drive_probe_(QString::fromStdString(cmd.drive))) {
        prepared.problem = tr("%1: is not a local fixed drive, so it cannot be repaired here.").arg(QString::fromStdString(cmd.drive));
        return prepared;
    }
    if (cmd.source.kind != maintenance::SourceKind::none) {
        if (const auto problem = source_probe_(kindName, QString::fromStdString(cmd.source.path)); !problem.isEmpty()) {
            prepared.problem = tr("The repair source cannot be used: %1").arg(problem);
            return prepared;
        }
    }
    prepared.command = cmd;
    prepared.system_volume = !cmd.drive.empty() && QString::fromStdString(cmd.drive).compare(system_drive_probe_(), Qt::CaseInsensitive) == 0;
    return prepared;
}

QVariantMap MaintenanceController::describeRepair(const QVariantMap& request) const {
    const auto prepared = prepareRepair(request);
    if (!prepared.command) return {{"ok", false}, {"message", prepared.problem}};
    const auto d = maintenance::describe_repair(*prepared.command, prepared.system_volume);
    const auto q = [](const std::string& text) { return QString::fromStdString(text); };
    QString blocked = blockedReason();
    if (blocked.isEmpty() && running()) blocked = tr("A tool is already running. Only one runs at a time.");
    return {{"ok", true},
            {"message", blocked},
            {"title", commandTitle(QString::fromStdString(prepared.command->key)) +
                          (prepared.command->drive.empty() ? QString() : QStringLiteral(" (%1:)").arg(q(prepared.command->drive)))},
            {"command", q(d.command)},
            {"changes", q(d.changes)},
            {"duration", q(d.duration)},
            {"network", q(d.network)},
            {"restart", q(d.restart)},
            {"stopping", q(d.stopping)},
            {"power", q(d.power)},
            {"answers", q(d.answers)},
            {"contactsWindowsUpdate", d.contacts_windows_update},
            {"schedulesAtRestart", d.schedules_at_restart},
            {"maySchedule", d.may_schedule_at_restart},
            {"needsUpdateAck", d.needs_update_ack},
            {"needsRestartAck", d.needs_restart_ack},
            {"systemVolume", prepared.system_volume}};
}

QVariantMap MaintenanceController::runRepair(const QVariantMap& request) {
    if (running()) return refuse(tr("A tool is already running. Only one runs at a time."));
    if (const auto blocked = blockedReason(); !blocked.isEmpty()) return refuse(blocked);
    const auto prepared = prepareRepair(request);
    if (!prepared.command) return refuse(prepared.problem);
    const auto& cmd = *prepared.command;
    maintenance::Confirmation confirmation;
    confirmation.command_text = request.value(QStringLiteral("confirmedCommand")).toString().toStdString();
    confirmation.windows_update_acknowledged = request.value(QStringLiteral("windowsUpdateAcknowledged")).toBool();
    confirmation.restart_acknowledged = request.value(QStringLiteral("restartAcknowledged")).toBool();
    if (const auto problem = maintenance::confirmation_problem(cmd, prepared.system_volume, confirmation); !problem.empty())
        return refuse(QString::fromStdString(problem));
    const bool wizardStep = request.value(QStringLiteral("wizard")).toBool();
    if (wizardStep && maintenance::wizard_command(wizard_.current()) != cmd.id)
        return refuse(tr("This repair is not the wizard's current step."));
    if (const auto busy = running_probe_(); !busy.isEmpty())
        return refuse(tr("Another Windows maintenance tool is already running (%1). Wait for it to finish, then try again.").arg(busy.join(QStringLiteral(", "))));
    QString problem;
    const auto spec = resolver_(cmd, &problem);
    if (!spec) return refuse(problem.isEmpty() ? tr("The tool could not be located.") : problem);

    LaunchPlan plan;
    plan.repair = true;
    plan.wizard = wizardStep;
    plan.input = maintenance::chkdsk_answers(cmd.id, prepared.system_volume);
    const auto d = maintenance::describe_repair(cmd, prepared.system_volume);
    plan.header << QStringLiteral("Confirmed by the user in ZeroDay Scanner: yes (exact command shown and confirmed)")
                << QStringLiteral("Windows Update contact: %1").arg(d.contacts_windows_update ? QStringLiteral("yes, acknowledged by the user") : QStringLiteral("no"))
                << QStringLiteral("Drive holds the running Windows: %1").arg(cmd.drive.empty() ? QStringLiteral("not applicable") : prepared.system_volume ? QStringLiteral("yes") : QStringLiteral("no"));
    if (!d.answers.empty()) plan.header << QStringLiteral("Answers given to the tool's questions: %1").arg(QString::fromStdString(d.answers));
    plan.header << QStringLiteral("Stopping: %1").arg(QString::fromStdString(d.stopping));
    return launch(cmd, *spec, plan);
}

QVariantMap MaintenanceController::launch(const maintenance::ResolvedCommand& cmd, const LaunchSpec& spec, const LaunchPlan& plan) {
    const auto command = QString::fromStdString(cmd.key);
    const auto runId = uid();
    const auto title = commandTitle(command) + (cmd.drive.empty() ? QString() : QStringLiteral(" (%1:)").arg(QString::fromStdString(cmd.drive)));
    const auto started = nowIso();
    const auto folder = logDirectory();
    const auto stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const auto suffix = cmd.drive.empty() ? QString() : QStringLiteral("-") + QString::fromStdString(cmd.drive);
    auto logPath = QStringLiteral("%1/%2-%3%4.log").arg(folder, stamp, command, suffix);
    const auto what = plan.repair ? tr("repair") : tr("check");
    if (!QDir().mkpath(folder)) return refuse(tr("The log folder could not be created, so the %1 was not started.").arg(what));
    for (int n = 2; QFileInfo::exists(logPath); ++n) logPath = QStringLiteral("%1/%2-%3%4-%5.log").arg(folder, stamp, command, suffix).arg(n);
    if (plan.wizard && !wizard_.begin(cmd.id)) return refuse(tr("This is not the wizard's current step."));
    if (ready_ && !insertRun(runId, command, QString::fromStdString(cmd.drive), started, logPath)) {
        if (plan.wizard) wizard_.abort_begin();
        return refuse(tr("The run could not be recorded, so the %1 was not started.").arg(what));
    }

    cancel_ = false;
    abandon_ = false;
    work_started_ = false;
    work_started_shown_ = false;
    current_repair_ = plan.repair;
    current_id_ = cmd.id;
    last_input_ = plan.input;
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
    if (plan.wizard) emit wizardChanged();

    auto shared = std::make_shared<Shared>();
    const bool isElevated = elevated_;
    const auto policy = maintenance::stop_policy(cmd.id);
    auto* worker = QThread::create([this, shared, cmd, spec, plan, logPath, title, runId, started, isElevated, policy] {
        QFile file(logPath);
        const bool logging = file.open(QIODevice::WriteOnly | QIODevice::Truncate);
        const auto write = [&](const QString& text) {
            if (logging) {
                file.write((text + QLatin1Char('\n')).toUtf8());
                if (plan.repair) file.flush();  // a repair log must survive the app being closed part-way
            }
        };
        write(plan.repair ? QStringLiteral("ZeroDay Scanner system repair (changes Windows)")
                          : QStringLiteral("ZeroDay Scanner system health check (read-only)"));
        write(QStringLiteral("%1: %2").arg(plan.repair ? QStringLiteral("Repair") : QStringLiteral("Check"), title));
        write(QStringLiteral("Command: %1").arg(QString::fromStdString(maintenance::command_text(cmd))));
        write(QStringLiteral("Program: %1").arg(QDir::toNativeSeparators(spec.executable)));
        write(QStringLiteral("Started (UTC): %1").arg(started));
        write(QStringLiteral("Administrator: %1").arg(isElevated ? QStringLiteral("yes") : QStringLiteral("no")));
        if (plan.wizard) write(QStringLiteral("Started from the guided repair wizard by a click."));
        for (const auto& line : plan.header) write(line);
        write(QStringLiteral("Progress lines are written to this file every 10 percent. The tool's output follows."));
        write(QString());

        std::vector<std::string> tail;
        int lastLoggedPercent = -1;
        const auto push = [&](const QString& line, int percent, bool working) {
            QMutexLocker lock(&shared->mutex);
            if (!line.isEmpty()) shared->lines << line;
            if (percent >= 0) shared->progress = percent;
            if (working) shared->work_started = true;
            if (!shared->posted) {
                shared->posted = true;
                QMetaObject::invokeMethod(this, [this, shared] { flush(shared); }, Qt::QueuedConnection);
            }
        };
        const auto noteWork = [&](const std::string& line) {
            if (policy != maintenance::StopPolicy::until_work_starts || work_started_.load() || !maintenance::shows_work_started(line)) return false;
            work_started_ = true;
            return true;
        };
        ProcessSinks sinks;
        sinks.line = [&](const std::string& line) {
            tail.push_back(line);
            if (static_cast<int>(tail.size()) > kInterpretLines + 100) tail.erase(tail.begin(), tail.begin() + 100);
            const auto text = QString::fromStdString(line);
            write(text);
            push(text, -1, noteWork(line));
        };
        sinks.progress = [&](int percent, const std::string& line) {
            if (percent == 100 || percent == 0 || percent / 10 != lastLoggedPercent / 10 || lastLoggedPercent < 0) {
                write(QString::fromStdString(line));
                lastLoggedPercent = percent;
            }
            push({}, percent, noteWork(line));
        };
        RunOptions options;
        options.killable = !plan.repair;
        options.input = plan.input;
        options.abandon = &abandon_;
        options.may_stop = [this, policy] { return policy == maintenance::StopPolicy::until_work_starts && !work_started_.load(); };
        const auto run = runProcess(spec, cancel_, sinks, options);

        if (run.abandoned) {
            write(QString());
            write(QStringLiteral("ZeroDay Scanner closed at %1 (UTC) while this repair was running. The tool was not stopped; it kept "
                                 "running without this app watching it, so its result is not in this log.").arg(nowIso()));
            if (logging) file.close();
            return;
        }

        std::vector<std::string> recent(tail.size() > static_cast<std::size_t>(kInterpretLines) ? tail.end() - kInterpretLines : tail.begin(), tail.end());
        Finished result;
        result.key = cmd.key;
        result.drive = cmd.drive;
        result.log_path = logPath;
        result.timed_out = run.timed_out;
        if (run.started) result.exit_code = run.exit_code;
        auto reading = maintenance::interpret_result(cmd.id, result.exit_code, run.cancelled, recent);
        if (run.timed_out || (run.output_limit && !plan.repair)) {
            reading.outcome = maintenance::Outcome::failed;
            reading.text = run.timed_out ? "The check was stopped after the time limit, so there is no result."
                                         : "The tool printed more output than this app keeps, so it was stopped and there is no result.";
        } else if (run.output_limit) {
            reading.text += " (The tool printed more than 32 MiB; output past that point was not recorded, but the repair was not stopped.)";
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
        if (run.stop_refused) write(QStringLiteral("A stop was requested after the tool had started working, so it was not stopped."));
        write(QStringLiteral("Output encoding: %1").arg(run.utf16 ? QStringLiteral("UTF-16") : QStringLiteral("UTF-8 or OEM code page")));
        write(QStringLiteral("Result as read by ZeroDay Scanner: %1").arg(QString::fromStdString(result.text)));
        if (logging) file.close();
        const bool wizardStep = plan.wizard;
        QMetaObject::invokeMethod(this, [this, shared, runId, title, result, wizardStep] {
            flush(shared);
            finishRun(runId, title, result, wizardStep);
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
    if (!canStop()) {
        status_ = stopNote();
        emit changed();
        return;
    }
    cancel_ = true;
    status_ = current_repair_ ? tr("Stopping… chkdsk has not started checking the drive, so stopping it changes nothing.")
                              : tr("Stopping… The check is read-only, so stopping it does not change Windows.");
    emit changed();
}

void MaintenanceController::flush(const std::shared_ptr<Shared>& shared) {
    QStringList lines;
    int percent = -1;
    bool working = false;
    {
        QMutexLocker lock(&shared->mutex);
        lines.swap(shared->lines);
        percent = shared->progress;
        working = shared->work_started;
        shared->posted = false;
    }
    if (percent >= 0 && percent != progress_) {
        progress_ = percent;
        emit progressChanged();
    }
    if (working && !work_started_shown_) {
        work_started_shown_ = true;
        emit changed();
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

void MaintenanceController::finishRun(const QString& runId, const QString& title, const Finished& result, bool wizardStep) {
    updateRun(runId, stateFor(result.outcome), result);
    if (wizardStep) {
        wizard_.record(result.outcome);
        emit wizardChanged();
    }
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
