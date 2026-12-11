#pragma once
// Docker section of Storage & caches (owner-approved 2026-12-11): lists containers,
// images, volumes and unused build cache through the Docker CLI and removes only the
// items the user ticked and confirmed. Every removal is permanent (Docker has no
// Recycle Bin), so QML asks for an explicit acknowledgement first.
#include "platform/docker_cli.hpp"

#include <QAbstractListModel>
#include <QObject>
#include <QThread>
#include <QVariantList>
#include <vector>

namespace zeroday {

class DockerItemModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(qulonglong selectedCount READ selectedCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedBytes READ selectedBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong reclaimableBytes READ reclaimableBytes NOTIFY summaryChanged)
public:
    enum Role { KindRole = Qt::UserRole + 1, NameRole, DetailRole, BytesRole, SizeKnownRole, BlockedRole, SelectedRole, SelectableRole, UsersRole };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<docker::Item> items);
    // Empty on success, otherwise why the row can't be selected.
    Q_INVOKABLE QString setSelected(int row, bool selected);
    // Selects every selectable item of one kind ("container", "image", "volume",
    // "build_cache"); with unusedOnly, only images and volumes no container uses.
    Q_INVOKABLE int selectKind(const QString& kind, bool unusedOnly);
    Q_INVOKABLE void clearSelection();
    // One entry per selected item for the confirmation: kind, name, bytes, sizeKnown.
    Q_INVOKABLE QVariantList selectedSummary() const;
    [[nodiscard]] qulonglong selectedCount() const;
    [[nodiscard]] qulonglong selectedBytes() const;
    [[nodiscard]] qulonglong reclaimableBytes() const;
    [[nodiscard]] QList<docker::Item> selectedItems() const;
    [[nodiscard]] const QList<docker::Item>& items() const { return items_; }
signals:
    void summaryChanged();
private:
    QList<docker::Item> items_;
    std::vector<bool> selected_;
};

class DockerController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    Q_PROPERTY(QString serverVersion READ serverVersion NOTIFY changed)
    Q_PROPERTY(QStringList gaps READ gaps NOTIFY changed)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    Q_PROPERTY(QObject* items READ itemsObject CONSTANT)
public:
    explicit DockerController(QObject* parent = nullptr);
    ~DockerController() override;
    // Tests: a fake CLI. An empty runner means "Docker is not installed".
    void setRunner(DockerRunner runner, bool installed);

    // "idle", "checking", "not_installed", "not_running", "ready", "failed", "removing".
    [[nodiscard]] QString state() const { return state_; }
    [[nodiscard]] QString status() const { return status_; }
    [[nodiscard]] bool busy() const { return thread_ != nullptr; }
    [[nodiscard]] bool installed() const { return installed_; }
    [[nodiscard]] QString serverVersion() const { return version_; }
    [[nodiscard]] QStringList gaps() const { return gaps_; }
    [[nodiscard]] QVariantList results() const { return results_; }
    [[nodiscard]] DockerItemModel& model() { return model_; }
    QObject* itemsObject() { return &model_; }

    // Lists Docker objects in the background (read-only).
    Q_INVOKABLE bool refresh();
    // Removes the selected items after the user confirmed them, including the
    // acknowledgement that Docker removal can't be undone. Each item is checked against
    // a fresh listing first and skipped if it changed, started or disappeared.
    Q_INVOKABLE bool removeSelected(bool acknowledgedPermanent);
    void waitForIdle();
signals:
    void changed();
    void finished(const QString& message);
private:
    void adopt(DockerInventory inventory);
    void startWorker(std::function<void()> work);

    DockerItemModel model_;
    DockerRunner runner_;
    bool installed_ = false;
    QString state_ = QStringLiteral("idle");
    QString status_;
    QString version_;
    QStringList gaps_;
    QVariantList results_;
    QThread* thread_ = nullptr;
};

} // namespace zeroday
