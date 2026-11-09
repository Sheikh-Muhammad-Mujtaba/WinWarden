#pragma once
#include "core/resource_policy.hpp"
#include <QString>
#include <QVariantList>

namespace zeroday {

// Reads CPU, memory, power and disk facts for the drive holding `target`.
// Read-only; no device is opened for writing.
SystemProfile detectSystemProfile(const QString& target);

// Graphics adapters for display only (the interface already renders on the GPU;
// scanning stays on the CPU, see PLAN.md §20).
QVariantList detectGraphicsAdapters();

QString diskKindLabel(DiskKind kind);

} // namespace zeroday
