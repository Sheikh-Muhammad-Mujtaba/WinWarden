#include "app/geo_store.hpp"
#include "platform/local_paths.hpp"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
#include <cmath>
namespace zeroday {
namespace {
bool publicAddress(QHostAddress address) {
    bool v4 = false; const auto ip4 = address.toIPv4Address(&v4);
    if (v4) address = QHostAddress(ip4);
    if (!address.isGlobal() || address.isPrivateUse() || address.isLinkLocal() || address.isSiteLocal()) return false;
    const QStringList reserved{"0.0.0.0/8","100.64.0.0/10","192.0.0.0/24","192.0.2.0/24","198.18.0.0/15","198.51.100.0/24","203.0.113.0/24","224.0.0.0/4","240.0.0.0/4",
        "2001:db8::/32","2001::/32","2001:10::/28","2001:20::/28"};
    for (const auto& subnet : reserved) if (address.isInSubnet(QHostAddress::parseSubnet(subnet))) return false;
    return address.protocol() != QAbstractSocket::IPv6Protocol || address.isInSubnet(QHostAddress::parseSubnet("2000::/3"));
}
}
bool GeoStore::load(const QString& path) {
    const auto problem = localPathProblem(path);
    if (!problem.isEmpty()) { error_ = problem; return false; }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error_ = file.errorString(); return false; }
    if (file.size() > 16 * 1024 * 1024) { error_ = "Geo dataset exceeds 16 MiB"; return false; }
    return parse(file.readAll());
}
bool GeoStore::parse(const QByteArray& bytes) {
    rows_.clear(); source_.clear(); error_.clear();
    const auto document = QJsonDocument::fromJson(bytes);
    auto fail = [&] { rows_.clear(); source_.clear(); error_ = "Invalid geo dataset: version, source, unique CIDR and valid coordinates are required"; return false; };
    if (bytes.size() > 16 * 1024 * 1024 || !document.isObject()) return fail();
    const auto object = document.object();
    if (object.value("version").toInt() != 1 || !object.value("source").isString() || !object.value("records").isArray()) return fail();
    source_ = object.value("source").toString().trimmed();
    const auto records = object.value("records").toArray();
    if (source_.isEmpty() || source_.size() > 512 || records.size() > 100000 || records.isEmpty()) return fail();
    QSet<QString> seen;
    for (const auto& value : records) {
        if (!value.isObject()) return fail();
        const auto row = value.toObject();
        const auto lat = row.value("latitude"), lon = row.value("longitude");
        const auto cidr = row.value("cidr").toString();
        const auto subnet = QHostAddress::parseSubnet(cidr);
        const auto label = row.value("label").toString();
        if (subnet.second < 0 || !lat.isDouble() || !lon.isDouble() || !std::isfinite(lat.toDouble()) || !std::isfinite(lon.toDouble()) ||
            std::abs(lat.toDouble()) > 90 || std::abs(lon.toDouble()) > 180 || label.size() > 256 || seen.contains(cidr)) return fail();
        seen.insert(cidr);
        rows_.append({subnet, lat.toDouble(), lon.toDouble(), label});
    }
    std::stable_sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) { return a.subnet.second > b.subnet.second; });
    return true;
}
QVariantMap GeoStore::lookup(const QString& ip) const {
    QHostAddress address(ip);
    if (!publicAddress(address)) return {};
    bool v4 = false; const auto ipv4 = address.toIPv4Address(&v4);
    if (v4) address = QHostAddress(ipv4);
    for (const auto& row : rows_) if (address.isInSubnet(row.subnet))
        return {{"ip", ip}, {"latitude", row.latitude}, {"longitude", row.longitude}, {"label", row.label}, {"source", source_}};
    return {};
}
QVariantList GeoStore::landPolygons() {
    QFile file(":/map/land.geojson");
    if (!file.open(QIODevice::ReadOnly)) return {};
    QVariantList polygons;
    for (const auto& value : QJsonDocument::fromJson(file.readAll()).object().value("features").toArray()) {
        const auto geometry = value.toObject().value("geometry").toObject();
        const auto coordinates = geometry.value("coordinates").toArray();
        if (geometry.value("type") == "Polygon") {
            if (!coordinates.isEmpty()) polygons.append(QVariant(coordinates.first().toArray().toVariantList()));
        } else if (geometry.value("type") == "MultiPolygon") for (const auto& polygon : coordinates) {
            if (!polygon.toArray().isEmpty()) polygons.append(QVariant(polygon.toArray().first().toArray().toVariantList()));
        }
    }
    return polygons;
}
void enrichNetworkMap(QVariantMap* report, const QString& path, std::atomic_bool& cancelled) {
    GeoStore geo; QVariantList points; QSet<QString> seen; int unknown = 0;
    auto coverage = report->value("coverage").toList();
    if (!QFileInfo::exists(path)) { coverage.append(QVariantMap{{"check", "offline-geolocation"}, {"state", "skipped"}, {"reason", "No offline location dataset imported"}}); report->insert("coverage", coverage); return; }
    if (!geo.load(path)) { coverage.append(QVariantMap{{"check", "offline-geolocation"}, {"state", "failed"}, {"reason", geo.error()}}); report->insert("coverage", coverage); return; }
    for (const auto& value : report->value("observations").toList()) {
        if (cancelled || seen.size() >= 1000) break;
        const auto ip = value.toMap().value("remoteAddress").toString();
        if (ip.isEmpty() || seen.contains(ip)) continue;
        seen.insert(ip);
        auto point = geo.lookup(ip);
        if (point.isEmpty()) ++unknown; else points.append(point);
    }
    report->insert("mapPoints", points); report->insert("mapUnknown", unknown); report->insert("mapSource", geo.source());
    coverage.append(QVariantMap{{"check", "offline-geolocation"}, {"state", cancelled ? "cancelled" : seen.size() >= 1000 ? "partial" : "completed"},
        {"reason", "User-supplied offline prefixes; approximate infrastructure locations. Private/reserved/unknown IPs remain unmapped. First 1000 unique endpoints only."}});
    report->insert("coverage", coverage);
}
}
