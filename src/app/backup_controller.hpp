#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace zeroday {
class BackupController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool elevated READ elevated CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QVariantList targets READ targets NOTIFY targetsChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QStringList logLines READ logLines NOTIFY logChanged)
public:
    explicit BackupController(bool elevated, QObject* parent = nullptr);
    bool supported() const;
    bool elevated() const { return elevated_; }
    bool running() const { return process_ && process_->state() != QProcess::NotRunning; }
    QVariantList targets() const { return targets_; }
    QString status() const { return status_; }
    QStringList logLines() const { return log_; }
    Q_INVOKABLE void refreshTargets();
    Q_INVOKABLE QVariantMap describe(const QString& target) const;
    Q_INVOKABLE QVariantMap start(const QString& target, const QString& confirmedCommand);
    static QString targetProblem(const QString& target, const QString& systemDrive);
    static QString commandText(const QString& target);
signals:
    void changed();
    void targetsChanged();
    void logChanged();
private:
    void appendOutput();
    bool elevated_ = false;
    QVariantList targets_;
    QString status_;
    QStringList log_;
    QPointer<QProcess> process_;
};
}
