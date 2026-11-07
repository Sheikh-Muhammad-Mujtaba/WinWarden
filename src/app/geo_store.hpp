#pragma once
#include <QHostAddress>
#include <QVariantMap>
#include <QVector>
#include <atomic>
namespace zeroday {
class GeoStore {
public:
    bool parse(const QByteArray& bytes);
    bool load(const QString& path);
    QVariantMap lookup(const QString& ip) const;
    QString error() const { return error_; }
    QString source() const { return source_; }
    qsizetype size() const { return rows_.size(); }
    static QVariantList landPolygons();
private:
    struct Row { QPair<QHostAddress, int> subnet; double latitude, longitude; QString label; };
    QVector<Row> rows_;
    QString error_, source_;
};
void enrichNetworkMap(QVariantMap* report, const QString& datasetPath, std::atomic_bool& cancelled);
}
