#pragma once
#include "app/package_scan.hpp"
#include <QString>
#include <QVariantList>

namespace zeroday {

struct PackageFindingsOutcome {
    QVariantList rows;   // finding rows in the shape the Findings page models use
    QString error;       // empty on success; nothing is saved when set
    QString scanId;
    int findings = 0;
};

// Saves findings for flagged packages (medium and high only) in the app's own database, through the
// same tables the file scan uses (scan, file_contents, file_observations, findings, coverage), so a
// finding can be reviewed, trusted, ignored or quarantined per file by the existing response
// service. Runs on the caller's thread with its own connection. Fills `findingId` on file hits.
PackageFindingsOutcome persistPackageFindings(const QString& databasePath, PackageScanResult& result);

} // namespace zeroday
