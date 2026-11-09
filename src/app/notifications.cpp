#include "app/notifications.hpp"

#include <QDateTime>
#include <QDebug>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTime>
#include <QUuid>
#include <algorithm>

namespace zeroday {
namespace {
constexpr int kShownLimit = 100;      // items kept in memory for the bell panel
constexpr int kRetainedLimit = 500;   // rows kept in the database
constexpr int kTitleLimit = 120;
constexpr int kBodyLimit = 500;
constexpr int kMinutesPerHour = 60;
constexpr int kHoursPerDay = 24;

QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }

struct Connection {
    QString name = uid();
    QSqlDatabase db;
    explicit Connection(const QString& path) : db(QSqlDatabase::addDatabase("QSQLITE", name)) {
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        db.open();
    }
    ~Connection() { db.close(); db = {}; QSqlDatabase::removeDatabase(name); }
    bool exec(const QString& sql, const QVariantList& args = {}) {
        QSqlQuery query(db);
        if (!query.prepare(sql)) { qWarning().noquote() << "Notification storage:" << query.lastError().text(); return false; }
        for (const auto& arg : args) query.addBindValue(arg);
        if (!query.exec()) { qWarning().noquote() << "Notification storage:" << query.lastError().text(); return false; }
        return true;
    }
};
} // namespace

NotificationCenter::NotificationCenter(bool ready, QString database, QObject* parent)
    : QObject(parent), ready_(ready), database_(std::move(database)) {
    if (ready_) {
        QSettings settings;
        close_to_tray_ = settings.value("notifications/closeToTray", false).toBool();
        for (std::size_t index = 0; index < kNoticeKindCount; ++index) {
            const auto name = QString::fromLatin1(notice_kind_name(static_cast<NoticeKind>(index)).data());
            prefs_.popups[index] = settings.value("notifications/popup/" + name, true).toBool();
        }
        prefs_.minimum = static_cast<NoticeSeverity>(std::clamp(settings.value("notifications/minimum", 0).toInt(), 0, 2));
        prefs_.quiet_hours = settings.value("notifications/quietHours", false).toBool();
        prefs_.quiet_start_minute = settings.value("notifications/quietStart", prefs_.quiet_start_minute).toInt();
        prefs_.quiet_end_minute = settings.value("notifications/quietEnd", prefs_.quiet_end_minute).toInt();
        load();
    }
}

int NotificationCenter::unread() const {
    return static_cast<int>(std::count_if(items_.begin(), items_.end(),
                                          [](const QVariant& item) { return item.toMap().value("read").toString().isEmpty(); }));
}

QVariantMap NotificationCenter::preferences() const {
    QVariantMap popups;
    for (std::size_t index = 0; index < kNoticeKindCount; ++index)
        popups.insert(QString::fromLatin1(notice_kind_name(static_cast<NoticeKind>(index)).data()), prefs_.popups[index]);
    return {{"popups", popups},
            {"minimum", QString::fromLatin1(notice_severity_name(prefs_.minimum).data())},
            {"quietHours", prefs_.quiet_hours},
            {"quietStartHour", prefs_.quiet_start_minute / kMinutesPerHour},
            {"quietEndHour", prefs_.quiet_end_minute / kMinutesPerHour}};
}

void NotificationCenter::setCloseToTray(bool value) {
    if (close_to_tray_ == value) return;
    close_to_tray_ = value;
    if (ready_) QSettings().setValue("notifications/closeToTray", value);
    emit settingsChanged();
}

void NotificationCenter::setTrayAvailable(bool value) {
    if (tray_available_ == value) return;
    tray_available_ = value;
    emit settingsChanged();
}

void NotificationCenter::post(NoticeKind kind, NoticeSeverity severity, const QString& titleInput,
                              const QString& bodyInput, const QString& link) {
    const auto title = titleInput.left(kTitleLimit);
    const auto body = bodyInput.left(kBodyLimit);
    const QVariantMap item{{"id", uid()}, {"created", now()}, {"kind", QString::fromLatin1(notice_kind_name(kind).data())},
                           {"severity", QString::fromLatin1(notice_severity_name(severity).data())},
                           {"title", title}, {"body", body}, {"link", link}, {"read", QString{}}};
    items_.prepend(item);
    while (items_.size() > kShownLimit) items_.removeLast();
    if (ready_) {
        Connection connection(database_);
        connection.exec("INSERT INTO notifications(id,created_utc,kind,severity,title,body,link) VALUES(?,?,?,?,?,?,?)",
                        {item["id"], item["created"], item["kind"], item["severity"], title, body,
                         link.isEmpty() ? QVariant{} : QVariant(link)});
        connection.exec(QString("DELETE FROM notifications WHERE id NOT IN (SELECT id FROM notifications ORDER BY created_utc DESC LIMIT %1)")
                            .arg(kRetainedLimit));
    }
    emit changed();
    const auto local = QTime::currentTime();
    const auto decision = decide_popup(kind, severity, prefs_, local.hour() * kMinutesPerHour + local.minute(),
                                       last_popup_.isValid() ? last_popup_.elapsed() : -1);
    if (!decision.show) return;
    last_popup_.restart();
    emit popupRequested(title, body, item["severity"].toString(), link);
}

void NotificationCenter::markRead(const QString& id) {
    const auto stamp = now();
    for (auto& value : items_) {
        auto item = value.toMap();
        if (item.value("id") != id || !item.value("read").toString().isEmpty()) continue;
        item["read"] = stamp;
        value = item;
        if (ready_) Connection(database_).exec("UPDATE notifications SET read_utc=? WHERE id=?", {stamp, id});
        emit changed();
        return;
    }
}

void NotificationCenter::markAllRead() {
    const auto stamp = now();
    for (auto& value : items_) {
        auto item = value.toMap();
        if (item.value("read").toString().isEmpty()) { item["read"] = stamp; value = item; }
    }
    if (ready_) Connection(database_).exec("UPDATE notifications SET read_utc=? WHERE read_utc IS NULL", {stamp});
    emit changed();
}

void NotificationCenter::clear() {
    items_.clear();
    if (ready_) Connection(database_).exec("DELETE FROM notifications");
    emit changed();
}

void NotificationCenter::setPopupEnabled(const QString& kind, bool enabled) {
    const auto parsed = parse_notice_kind(kind.toStdString());
    if (!parsed) return;
    prefs_.popups[static_cast<std::size_t>(*parsed)] = enabled;
    savePreferences();
}

void NotificationCenter::setMinimumSeverity(const QString& severity) {
    prefs_.minimum = severity == "high" ? NoticeSeverity::high : severity == "warning" ? NoticeSeverity::warning : NoticeSeverity::info;
    savePreferences();
}

void NotificationCenter::setQuietHours(bool enabled, int startHour, int endHour) {
    prefs_.quiet_hours = enabled;
    prefs_.quiet_start_minute = std::clamp(startHour, 0, kHoursPerDay - 1) * kMinutesPerHour;
    prefs_.quiet_end_minute = std::clamp(endHour, 0, kHoursPerDay - 1) * kMinutesPerHour;
    savePreferences();
}

void NotificationCenter::savePreferences() {
    if (ready_) {
        QSettings settings;
        for (std::size_t index = 0; index < kNoticeKindCount; ++index)
            settings.setValue("notifications/popup/" + QString::fromLatin1(notice_kind_name(static_cast<NoticeKind>(index)).data()),
                              prefs_.popups[index]);
        settings.setValue("notifications/minimum", static_cast<int>(prefs_.minimum));
        settings.setValue("notifications/quietHours", prefs_.quiet_hours);
        settings.setValue("notifications/quietStart", prefs_.quiet_start_minute);
        settings.setValue("notifications/quietEnd", prefs_.quiet_end_minute);
    }
    emit settingsChanged();
}

void NotificationCenter::load() {
    Connection connection(database_);
    QSqlQuery query(connection.db);
    if (!query.exec(QString("SELECT id,created_utc,kind,severity,title,body,COALESCE(link,''),COALESCE(read_utc,'') "
                            "FROM notifications ORDER BY created_utc DESC LIMIT %1").arg(kShownLimit)))
        return;
    while (query.next())
        items_.append(QVariantMap{{"id", query.value(0)}, {"created", query.value(1)}, {"kind", query.value(2)},
                                  {"severity", query.value(3)}, {"title", query.value(4)}, {"body", query.value(5)},
                                  {"link", query.value(6)}, {"read", query.value(7)}});
}

} // namespace zeroday
