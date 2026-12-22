#pragma once

#include <QString>
#include <QStringList>

namespace atlas::app {

// A shortcut with a letter, = or - names a key of an English keyboard. On an Arabic or
// Urdu keyboard the same key types another sign, and Qt looks for that one. This gives
// the shortcut and, where it differs, the same key as `layout` (an HKL) names it.
[[nodiscard]] QStringList shortcutKeys(const QString& sequence, void* layout);

} // namespace atlas::app
