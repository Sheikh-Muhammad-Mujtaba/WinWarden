CREATE TABLE investigation_reports (
    scan_id TEXT PRIMARY KEY NOT NULL REFERENCES scans(id),
    report_json TEXT NOT NULL
);
