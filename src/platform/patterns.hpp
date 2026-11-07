#pragma once
#include "platform/collectors.hpp"
namespace zeroday {
bool patternEngineAvailable();
QVariantMap collectPatterns(const QString& root, std::atomic_bool& cancelled, const Progress& progress,
                           const QString& excludedRoot = {});
}
