#pragma once

#include <QString>

namespace atlas::app {

// Makes Windows write the file out, so that it survives a power cut. False when the
// drive says it could not.
[[nodiscard]] bool flushToDisk(const QString& path);

// Puts `replacement` in the place of `target`, keeping the target's attributes and
// security on Windows and its permissions elsewhere. The old file is held under
// another name until the new one is in place, so a failure half way puts it back.
// Waits up to two seconds for a program that is just reading the target.
[[nodiscard]] bool replaceFile(const QString& target, const QString& replacement);

// For a file that is gone from its place: puts back the one an interrupted
// replaceFile set aside beside it. True when `target` is there again.
bool returnSetAsideFile(const QString& target);

} // namespace atlas::app
