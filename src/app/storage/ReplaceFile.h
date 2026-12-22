#pragma once

#include <QString>

namespace atlas::app {

// Puts `replacement` in the place of `target`, keeping the target's attributes and
// security on Windows and its permissions elsewhere. The old file is held under
// another name until the new one is in place, so a failure half way puts it back.
[[nodiscard]] bool replaceFile(const QString& target, const QString& replacement);

// For a file that is gone from its place: puts back the one an interrupted
// replaceFile set aside beside it. True when `target` is there again.
bool returnSetAsideFile(const QString& target);

} // namespace atlas::app
