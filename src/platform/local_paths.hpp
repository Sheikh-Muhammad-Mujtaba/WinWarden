#pragma once
#include <QString>
namespace zeroday {
// Returns a reason to refuse; empty means an existing local non-reparse path.
QString localPathProblem(const QString& path);
QString fileIdentity(const QString& path);
}
