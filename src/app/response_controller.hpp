#pragma once
#include <QObject>
#include <QPointer>
#include <QThread>
#include <QUrl>
#include <QVariantMap>
#include <atomic>
namespace zeroday {
class ResponseController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QVariantList journal READ journal NOTIFY changed)
public:
    ResponseController(bool ready, QString database, QObject* parent = nullptr);
    ~ResponseController() override;
    bool busy() const { return busy_; }
    bool supported() const;
    QString status() const { return status_; }
    QVariantMap selection() const { return selection_; }
    QVariantList entries() const { return entries_; }
    QVariantList journal() const { return journal_; }
    Q_INVOKABLE bool selectAction(const QString& finding, const QString& action);
    Q_INVOKABLE bool selectVaultDelete(const QString& entry);
    Q_INVOKABLE void execute(const QString& path, const QString& sha256, const QUrl& destination);
    Q_INVOKABLE void refresh();
    void setTestSelection(const QVariantMap& value) { selection_ = value; emit changed(); }
    void setTestEntries(const QVariantList& value) { entries_ = value; emit changed(); }
signals:
    void operationFinished(bool ok, const QString& message);
    void changed();
private:
    void work(bool recovery, const QString& path = {}, const QString& hash = {}, const QString& destination = {});
    QString database_, status_ = "Choose an eligible saved file finding to review a response.";
    bool ready_ = false, busy_ = false;
    QVariantMap selection_;
    QVariantList entries_, journal_;
    QPointer<QThread> thread_;
    std::atomic_bool cancelled_{false};
};
}
