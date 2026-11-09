#pragma once
#include <QString>

namespace zeroday {

// Shows an existing local file or folder selected in File Explorer. It never
// opens or runs the item. False when the path is missing, not local or unsafe.
bool revealInFileManager(const QString& path);

} // namespace zeroday
