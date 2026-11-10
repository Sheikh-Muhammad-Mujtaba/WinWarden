#pragma once
#include <QByteArray>
#include <QString>
#include <cstdint>

namespace zeroday {

struct BoundedRead {
    enum class State { ok, too_large, unreadable, not_regular, changed };
    State state = State::unreadable;
    QByteArray data;  // the whole file, only when state is ok
    QString reason;
};

// Reads a regular local file completely, through one handle that never follows a reparse
// point, and only when it is at most `maxBytes`. `expectedSize` is the size seen in the
// directory listing; a different size at open time is reported as "changed". The content is
// returned in memory and is never executed, imported or written anywhere.
BoundedRead readBounded(const QString& path, std::uint64_t expectedSize, std::uint64_t maxBytes);

} // namespace zeroday
