#pragma once
#include <QVariantMap>
#include <atomic>
namespace zeroday {
QVariantMap probeLocalFile(const QString& path, std::atomic_bool& cancel,
                          quint64 limit = 64 * 1024 * 1024, bool signature = true,
                          QByteArray* content = nullptr);
}
