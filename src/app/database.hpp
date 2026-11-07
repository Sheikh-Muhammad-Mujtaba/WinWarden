#pragma once

#include <QString>

namespace zeroday {
struct DatabaseStatus {
    bool ready{false};
    QString message;
    QString path;
};

// Opens the app's own local database only. Never opens a scan target for writing.
[[nodiscard]] DatabaseStatus initialize_database(const QString& test_path = {});
}
