#pragma once
#include <QString>
#include <QVariantMap>
namespace zeroday {
// Must run on the owning worker thread. Atomically persists a collector result,
// attaching generated finding IDs and scan metadata to the returned report.
QString persistInvestigationReport(const QString& database, QVariantMap* report,
    const QString& started, const QString& indicatorDate);
}
