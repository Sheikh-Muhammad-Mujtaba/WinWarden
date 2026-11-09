#pragma once
#include "core/html_report.hpp"
#include <QString>
#include <QVariantMap>

namespace zeroday {

struct HtmlExportContext {
    QString database;       // read-only lookups: sizes, first/last seen, journal
    QString appVersion;
    QString indicatorInfo;  // description of the bundled indicator feed
    bool administrator = false;
    bool redact = false;
    bool collectSystem = true;  // tests pass false and set system details themselves
    QString generatedUtc;       // empty: now
};

// Builds report data from a loaded scan report (InvestigationController::report).
// Opens its own database connection, so it may run on a worker thread.
report::ReportData buildHtmlReportData(const QVariantMap& scan, const HtmlExportContext& context);

// Reads Windows edition, CPU, memory, drives and graphics adapters locally.
report::SystemInfo collectSystemInfo();

// Writes the report atomically to `path`; returns an error message or an empty string.
QString writeHtmlReport(const QString& path, const report::ReportData& data, const report::Options& options);

// Names hidden by the redact option besides the computer and sign-in names.
std::vector<std::string> extraRedactions();

} // namespace zeroday
