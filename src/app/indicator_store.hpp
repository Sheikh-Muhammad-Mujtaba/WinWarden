#pragma once
#include <QHash>
#include <QString>
#include <QVector>

namespace zeroday {
struct Indicator {
    QString value, tier, confidence, source, type;
};
class IndicatorStore {
public:
    bool load(const QString& path = QStringLiteral(":/indicators/adfection_iocs.txt"));
    bool parse(const QByteArray& bytes);
    QVector<Indicator> matchText(const QString& text) const;
    const Indicator* matchHash(const QString& hash) const;
    const QString& error() const { return error_; }
    const QString& asOf() const { return as_of_; }
    qsizetype size() const { return indicators_.size(); }
    const QVector<Indicator>& entries() const { return indicators_; }
private:
    QVector<Indicator> indicators_;
    QHash<QString, qsizetype> hashes_;
    QString error_, as_of_;
};
}
