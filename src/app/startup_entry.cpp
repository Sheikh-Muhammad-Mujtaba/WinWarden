#include "app/startup_entry.hpp"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace zeroday {
namespace {

#ifdef Q_OS_WIN
constexpr auto kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";

class RunKeyBackend final : public StartupBackend {
public:
    explicit RunKeyBackend(const char* valueName) : name_(QString::fromLatin1(valueName)) {}
    bool read(QString* command) const override {
        QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
        const auto& name = name_;
        if (!run.contains(name)) return false;
        if (command) *command = run.value(name).toString();
        return true;
    }
    bool write(const QString& command, QString* error) override {
        QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
        run.setValue(name_, command);
        run.sync();
        if (run.status() == QSettings::NoError) return true;
        if (error) *error = QObject::tr("Windows refused to save the startup entry");
        return false;
    }
    bool erase(QString* error) override {
        QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
        run.remove(name_);
        run.sync();
        if (run.status() == QSettings::NoError) return true;
        if (error) *error = QObject::tr("Windows refused to remove the startup entry");
        return false;
    }
private:
    QString name_;
};
#endif

} // namespace

std::unique_ptr<StartupBackend> makeRunKeyBackend(const char* valueName) {
#ifdef Q_OS_WIN
    return std::make_unique<RunKeyBackend>(valueName);
#else
    Q_UNUSED(valueName);
    return nullptr;
#endif
}

QString migrateLegacyStartupEntry(StartupBackend& legacy, StartupBackend& current, const QString& executablePath) {
    if (!legacy.read(nullptr)) return {};
    const auto command = startupCommand(executablePath);
    if (command.isEmpty()) return QObject::tr("The program path cannot be used for the startup entry");
    QString error;
    if (!current.read(nullptr) && !current.write(command, &error)) return error;
    if (!legacy.erase(&error)) return error;
    return {};
}

QString startupCommand(const QString& executablePath) {
    if (executablePath.isEmpty() || executablePath.contains(u'"') || executablePath.contains(u'\n') ||
        !QFileInfo(executablePath).isAbsolute())
        return {};
    return QStringLiteral("\"%1\" %2").arg(QDir::toNativeSeparators(executablePath), QString::fromLatin1(kStartupArguments));
}

StartupController::StartupController(std::unique_ptr<StartupBackend> backend, QString executablePath, QObject* parent)
    : QObject(parent), backend_(std::move(backend)), path_(std::move(executablePath)) {
    refresh();
}

void StartupController::refresh() {
    enabled_ = false;
    stored_.clear();
    status_.clear();
    if (!backend_) {
        status_ = tr("Start with Windows is not available on this platform.");
    } else if (backend_->read(&stored_)) {
        enabled_ = true;
        if (stored_ != startupCommand(path_))
            status_ = tr("The startup entry points to another copy of the app. Turn it off here, or off and on again to use this copy.");
    }
    emit changed();
}

QVariantMap StartupController::enable(bool confirmed) {
    if (!backend_) return {{"ok", false}, {"message", tr("Start with Windows is not available on this platform.")}};
    if (!confirmed) return {{"ok", false}, {"message", tr("Nothing was changed: the startup entry needs your confirmation.")}};
    const auto command = startupCommand(path_);
    if (command.isEmpty()) return {{"ok", false}, {"message", tr("This copy of the app has no usable file path for a startup entry.")}};
    QString error;
    if (!backend_->write(command, &error)) {
        refresh();
        return {{"ok", false}, {"message", error}};
    }
    refresh();
    return {{"ok", enabled_}, {"message", enabled_ ? tr("WinWarden will start minimized in the notification area when you sign in. "
                                                       "Nothing scans until a schedule or you start it.")
                                                  : tr("The startup entry could not be verified after saving it.")}};
}

QVariantMap StartupController::disable() {
    if (!backend_) return {{"ok", false}, {"message", tr("Start with Windows is not available on this platform.")}};
    QString error;
    if (!backend_->erase(&error)) {
        refresh();
        return {{"ok", false}, {"message", error}};
    }
    refresh();
    return {{"ok", !enabled_}, {"message", enabled_ ? tr("The startup entry is still present.") : tr("Start with Windows is off. The entry was removed.")}};
}

} // namespace zeroday
