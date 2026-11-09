#pragma once
#include <QObject>
#include <QString>
#include <QStringList>

namespace zeroday {

// Process-level helpers for administrator mode (PLAN.md §17). Elevation only ever
// happens through the normal UAC prompt after the user accepts it.
enum class RelaunchResult { started, declined, failed };

bool isProcessElevated();
// Starts this executable again through UAC ("runas") with the given arguments.
RelaunchResult relaunchElevated(const QStringList& arguments);
// Removes the current directory from DLL search and limits it to safe default folders.
void hardenDllSearch();
QString currentAccount();
// True when the executable folder is under Program Files (not writable by standard users).
bool runsFromProtectedFolder(const QString& executableDirectory);

// Settings key for "ask for administrator rights when the app opens" (default on).
inline constexpr auto kPromptAtLaunchKey = "security/askAdminAtLaunch";

class ElevationState final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool elevated READ elevated CONSTANT)
    Q_PROPERTY(bool declined READ declined CONSTANT)
    Q_PROPERTY(QString account READ account CONSTANT)
    Q_PROPERTY(bool protectedFolder READ protectedFolder CONSTANT)
    Q_PROPERTY(bool promptAtLaunch READ promptAtLaunch WRITE setPromptAtLaunch NOTIFY promptAtLaunchChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
public:
    explicit ElevationState(bool persist, QObject* parent = nullptr);
    bool elevated() const { return elevated_; }
    bool declined() const { return declined_; }
    QString account() const { return account_; }
    bool protectedFolder() const { return protected_folder_; }
    bool promptAtLaunch() const { return prompt_at_launch_; }
    QString status() const { return status_; }
    void setPromptAtLaunch(bool value);
    // Called once by main() when the user declined the launch-time UAC prompt.
    void setDeclined(bool value) { declined_ = value; }
    // Asks Windows to start an elevated copy; quits this one only if that started.
    Q_INVOKABLE void restartElevated();
signals:
    void promptAtLaunchChanged();
    void statusChanged();
private:
    bool persist_ = false;
    bool elevated_ = false;
    bool declined_ = false;
    bool protected_folder_ = false;
    bool prompt_at_launch_ = true;
    QString account_;
    QString status_;
};

} // namespace zeroday
