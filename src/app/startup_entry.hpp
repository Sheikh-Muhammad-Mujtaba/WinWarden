#pragma once
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <memory>

namespace zeroday {

// "Start with Windows" (PLAN.md section 13, AGENTS.md "Automation and system maintenance").
//
// Design decision: a per-user HKCU Run entry, not a Task Scheduler task. A task that runs with
// highest privileges would start the app elevated at sign-in without a UAC prompt, which
// AGENTS.md forbids ("never elevate silently or bypass UAC"). A Run entry starts the app in the
// signed-in user's normal token, with --no-elevate, in limited mode and minimized to the tray.
// The entry is created only from Settings after the user confirms, is off by default, is listed
// there, and the installer's uninstaller removes it.

inline constexpr auto kStartupValueName = "WinWarden";
// The value name used before the product was renamed from ZeroDay Scanner (v0.3.0).
inline constexpr auto kLegacyStartupValueName = "ZeroDayScanner";
inline constexpr auto kStartupArguments = "--background --no-elevate";

// The OS side, behind an interface so tests never touch the real registry.
class StartupBackend {
public:
    virtual ~StartupBackend() = default;
    // True when an entry named kStartupValueName exists; `command` receives its stored command line.
    [[nodiscard]] virtual bool read(QString* command) const = 0;
    virtual bool write(const QString& command, QString* error) = 0;
    virtual bool erase(QString* error) = 0;
};

// HKCU\Software\Microsoft\Windows\CurrentVersion\Run on Windows; reports unavailable elsewhere.
// `valueName` defaults to kStartupValueName.
[[nodiscard]] std::unique_ptr<StartupBackend> makeRunKeyBackend(const char* valueName = kStartupValueName);

// Product rename: a "Start with Windows" entry the user created under the old name is moved to
// the new name and pointed at `executablePath` (the old program folder is removed by the
// installer). Nothing is created when there was no old entry. Returns an error or empty.
QString migrateLegacyStartupEntry(StartupBackend& legacy, StartupBackend& current, const QString& executablePath);

// "C:\path\app.exe" --background --no-elevate. Empty when the path is unusable (empty, relative, or
// containing a quote).
[[nodiscard]] QString startupCommand(const QString& executablePath);

class StartupController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString command READ command NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    // `executablePath` is what the entry will launch (the running executable in production).
    StartupController(std::unique_ptr<StartupBackend> backend, QString executablePath, QObject* parent = nullptr);

    bool enabled() const { return enabled_; }
    bool available() const { return backend_ != nullptr; }
    // The command stored in the entry when present, otherwise the one that would be stored.
    QString command() const { return enabled_ ? stored_ : startupCommand(path_); }
    QString status() const { return status_; }

    // Creates the entry. Nothing is written unless `confirmed` is true (the Settings dialog passes
    // it after the user accepts). Returns {ok, message}.
    Q_INVOKABLE QVariantMap enable(bool confirmed);
    // Removes the entry. Returns {ok, message}.
    Q_INVOKABLE QVariantMap disable();
    Q_INVOKABLE void refresh();

signals:
    void changed();

private:
    std::unique_ptr<StartupBackend> backend_;
    QString path_;
    QString stored_;
    QString status_;
    bool enabled_ = false;
};

} // namespace zeroday
