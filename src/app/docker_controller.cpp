#include "app/docker_controller.hpp"

#include <QDebug>
#include <QMetaObject>
#include <algorithm>

namespace zeroday {
namespace {

constexpr int kRemovalTimeoutMs = 10 * 60 * 1000;  // a large image or build-cache prune can take minutes

QString fromStd(const std::string& text) { return QString::fromStdString(text); }

QString kindLabel(docker::Kind kind) {
    switch (kind) {
    case docker::Kind::container: return QObject::tr("Container");
    case docker::Kind::image: return QObject::tr("Image");
    case docker::Kind::volume: return QObject::tr("Volume");
    case docker::Kind::build_cache: return QObject::tr("Build cache");
    }
    return {};
}

QString reasonText(const std::string& reason) {
    if (reason == "Running. Stop it in Docker Desktop first.") return QObject::tr("Running. Stop it in Docker Desktop first.");
    if (reason == "No unused build cache.") return QObject::tr("No unused build cache.");
    return fromStd(reason);
}

bool sameItem(const docker::Item& a, const docker::Item& b) { return a.kind == b.kind && a.id == b.id; }

} // namespace

// ---- DockerItemModel ------------------------------------------------------------

int DockerItemModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(items_.size()); }

QHash<int, QByteArray> DockerItemModel::roleNames() const {
    return {{KindRole, "kind"}, {NameRole, "name"}, {DetailRole, "detail"}, {BytesRole, "bytes"}, {SizeKnownRole, "sizeKnown"},
            {BlockedRole, "blocked"}, {SelectedRole, "selected"}, {SelectableRole, "selectable"}, {UsersRole, "users"}};
}

QVariant DockerItemModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= items_.size()) return {};
    const auto& item = items_[index.row()];
    switch (role) {
    case KindRole: return fromStd(std::string(docker::kind_name(item.kind)));
    case NameRole: return fromStd(item.name);
    case DetailRole: return fromStd(item.detail);
    case BytesRole: return static_cast<qulonglong>(item.bytes);
    case SizeKnownRole: return item.size_known;
    case BlockedRole: return reasonText(docker::blocked_reason(item));
    case SelectedRole: return selected_[static_cast<std::size_t>(index.row())];
    case SelectableRole: return docker::blocked_reason(item).empty();
    case UsersRole: return item.users;
    default: return {};
    }
}

void DockerItemModel::replace(QList<docker::Item> items) {
    beginResetModel();
    std::stable_sort(items.begin(), items.end(), [](const docker::Item& a, const docker::Item& b) {
        if (a.kind != b.kind) return docker::removal_order(a.kind) < docker::removal_order(b.kind);
        return a.bytes > b.bytes;
    });
    items_ = std::move(items);
    selected_.assign(static_cast<std::size_t>(items_.size()), false);  // nothing is selected for the user
    endResetModel();
    emit summaryChanged();
}

QString DockerItemModel::setSelected(int row, bool selected) {
    if (row < 0 || row >= items_.size()) return tr("This item is no longer listed.");
    const auto blocked = docker::blocked_reason(items_[row]);
    if (selected && !blocked.empty()) return reasonText(blocked);
    selected_[static_cast<std::size_t>(row)] = selected;
    emit dataChanged(index(row), index(row), {SelectedRole});
    emit summaryChanged();
    return {};
}

int DockerItemModel::selectKind(const QString& kind, bool unusedOnly) {
    const auto parsed = docker::parse_kind(kind.toStdString());
    if (!parsed) return 0;
    int count = 0;
    for (int row = 0; row < items_.size(); ++row) {
        const auto& item = items_[row];
        if (item.kind != *parsed || !docker::blocked_reason(item).empty()) continue;
        if (unusedOnly && item.users != 0) continue;
        selected_[static_cast<std::size_t>(row)] = true;
        ++count;
    }
    if (!items_.isEmpty()) emit dataChanged(index(0), index(static_cast<int>(items_.size()) - 1), {SelectedRole});
    emit summaryChanged();
    return count;
}

void DockerItemModel::clearSelection() {
    std::fill(selected_.begin(), selected_.end(), false);
    if (!items_.isEmpty()) emit dataChanged(index(0), index(static_cast<int>(items_.size()) - 1), {SelectedRole});
    emit summaryChanged();
}

QList<docker::Item> DockerItemModel::selectedItems() const {
    QList<docker::Item> out;
    for (int row = 0; row < items_.size(); ++row)
        if (selected_[static_cast<std::size_t>(row)] && docker::blocked_reason(items_[row]).empty()) out << items_[row];
    return out;
}

QVariantList DockerItemModel::selectedSummary() const {
    QVariantList out;
    for (const auto& item : selectedItems())
        out << QVariantMap{{"kind", kindLabel(item.kind)}, {"name", fromStd(item.name)}, {"bytes", static_cast<qulonglong>(item.bytes)}, {"sizeKnown", item.size_known}};
    return out;
}

qulonglong DockerItemModel::selectedCount() const { return static_cast<qulonglong>(selectedItems().size()); }

qulonglong DockerItemModel::selectedBytes() const {
    qulonglong total = 0;
    for (const auto& item : selectedItems()) total += item.bytes;
    return total;
}

qulonglong DockerItemModel::reclaimableBytes() const {
    // Everything that is not a running container; images and volumes a container uses are
    // counted too, because they can go once that container is removed.
    qulonglong total = 0;
    for (const auto& item : items_) if (docker::blocked_reason(item).empty()) total += item.bytes;
    return total;
}

// ---- DockerController --------------------------------------------------------------

DockerController::DockerController(QObject* parent) : QObject(parent) {
    const auto executable = dockerExecutable();
    installed_ = !executable.isEmpty();
    if (installed_) runner_ = processDockerRunner(executable);
    connect(&model_, &DockerItemModel::summaryChanged, this, &DockerController::changed);
}

DockerController::~DockerController() { waitForIdle(); }

void DockerController::setRunner(DockerRunner runner, bool installed) {
    runner_ = std::move(runner);
    installed_ = installed && static_cast<bool>(runner_);
    emit changed();
}

void DockerController::waitForIdle() {
    if (thread_) thread_->wait();
}

void DockerController::startWorker(std::function<void()> work) {
    thread_ = QThread::create(std::move(work));
    connect(thread_, &QThread::finished, this, [this] {
        thread_->deleteLater();
        thread_ = nullptr;
        emit changed();
    });
    thread_->start(QThread::LowPriority);
    emit changed();
}

bool DockerController::refresh() {
    if (busy()) return false;
    if (!installed_) {
        state_ = QStringLiteral("not_installed");
        status_ = tr("Docker Desktop isn't installed on this PC.");
        model_.replace({});
        emit changed();
        return false;
    }
    state_ = QStringLiteral("checking");
    status_ = tr("Asking Docker what it stores…");
    results_.clear();
    const auto runner = runner_;
    startWorker([this, runner] {
        auto inventory = readDockerInventory(runner);
        QMetaObject::invokeMethod(this, [this, inventory = std::move(inventory)]() mutable { adopt(std::move(inventory)); }, Qt::QueuedConnection);
    });
    return true;
}

void DockerController::adopt(DockerInventory inventory) {
    switch (inventory.state) {
    case DockerState::not_installed: state_ = QStringLiteral("not_installed"); break;
    case DockerState::not_running: state_ = QStringLiteral("not_running"); break;
    case DockerState::failed: state_ = QStringLiteral("failed"); break;
    case DockerState::ready: state_ = QStringLiteral("ready"); break;
    }
    version_ = inventory.serverVersion;
    gaps_ = inventory.gaps;
    model_.replace(inventory.items);
    if (inventory.state == DockerState::ready) {
        int containers = 0, images = 0, volumes = 0;
        for (const auto& item : inventory.items) {
            if (item.kind == docker::Kind::container) ++containers;
            else if (item.kind == docker::Kind::image) ++images;
            else if (item.kind == docker::Kind::volume) ++volumes;
        }
        status_ = tr("%1 containers, %2 images and %3 volumes found.").arg(containers).arg(images).arg(volumes);
    } else {
        status_ = inventory.message;
    }
    emit changed();
}

bool DockerController::removeSelected(bool acknowledgedPermanent) {
    if (busy()) { status_ = tr("Docker is still busy with the last request."); emit changed(); return false; }
    if (!acknowledgedPermanent) { status_ = tr("Confirm that Docker removal can't be undone first."); emit changed(); return false; }
    const auto chosen = model_.selectedItems();
    if (chosen.isEmpty()) { status_ = tr("Nothing is selected."); emit changed(); return false; }
    state_ = QStringLiteral("removing");
    status_ = tr("Removing %1 Docker items…").arg(chosen.size());
    results_.clear();
    const auto runner = runner_;
    startWorker([this, runner, chosen] {
        QVariantList results;
        int removed = 0, skipped = 0, failed = 0;
        // Revalidate against a fresh listing: an item that disappeared or a container
        // that was started since the user confirmed is skipped, never forced.
        const auto fresh = readDockerInventory(runner);
        auto ordered = chosen;
        std::stable_sort(ordered.begin(), ordered.end(), [](const docker::Item& a, const docker::Item& b) {
            return docker::removal_order(a.kind) < docker::removal_order(b.kind);
        });
        for (const auto& item : ordered) {
            QString outcome, reason;
            const auto now = std::find_if(fresh.items.begin(), fresh.items.end(), [&](const docker::Item& f) { return sameItem(f, item); });
            const auto args = docker::removal_args(item);
            if (fresh.state != DockerState::ready) {
                outcome = QStringLiteral("skipped"); reason = fresh.message;
            } else if (item.kind != docker::Kind::build_cache && now == fresh.items.end()) {
                outcome = QStringLiteral("skipped"); reason = tr("No longer listed by Docker.");
            } else if (now != fresh.items.end() && !docker::blocked_reason(*now).empty()) {
                outcome = QStringLiteral("skipped"); reason = reasonText(docker::blocked_reason(*now));
            } else if (args.empty()) {
                outcome = QStringLiteral("skipped"); reason = tr("Its ID or name didn't pass validation.");
            } else {
                QStringList arguments;
                for (const auto& arg : args) arguments << fromStd(arg);
                const auto run = runner(arguments, kRemovalTimeoutMs);
                if (run.started && !run.timedOut && run.exitCode == 0) {
                    outcome = QStringLiteral("removed"); reason = tr("Removed by Docker.");
                } else {
                    outcome = QStringLiteral("failed");
                    reason = run.timedOut ? tr("Docker didn't finish in time.")
                           : !run.error.isEmpty() ? run.error.section(u'\n', 0, 0) : tr("Docker refused (exit code %1).").arg(run.exitCode);
                }
            }
            if (outcome == QStringLiteral("removed")) ++removed;
            else if (outcome == QStringLiteral("skipped")) ++skipped;
            else ++failed;
            // App log: kind, name, outcome. Docker object names are local metadata, kept local.
            qInfo().noquote() << "docker cleanup:" << QString::fromStdString(std::string(docker::kind_name(item.kind)))
                              << QString::fromStdString(item.name) << outcome << reason;
            results << QVariantMap{{"kind", kindLabel(item.kind)}, {"name", fromStd(item.name)}, {"outcome", outcome}, {"reason", reason},
                                   {"bytes", static_cast<qulonglong>(item.bytes)}};
        }
        const auto after = readDockerInventory(runner);
        QMetaObject::invokeMethod(this, [this, results, removed, skipped, failed, after]() mutable {
            adopt(after);
            results_ = results;
            status_ = tr("%1 removed, %2 skipped, %3 failed.").arg(removed).arg(skipped).arg(failed);
            emit changed();
            emit finished(status_);
        }, Qt::QueuedConnection);
    });
    return true;
}

} // namespace zeroday
