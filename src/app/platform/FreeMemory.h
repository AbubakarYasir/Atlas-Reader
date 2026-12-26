#pragma once

#include <QtTypes>

#include <optional>

namespace atlas::app {

// Whether there is room for `bytes` more and a rest to work with. The PDF engine ends the
// whole program when memory runs out, so Atlas looks before it asks for a large piece.
[[nodiscard]] bool memoryFor(qint64 bytes);

// The engine counts a file's bytes in 32 bits.
inline constexpr qint64 kLargestPdf = 0xFFFF'FFFFLL;

// For the tests: what counts as free, instead of what Windows says.
void setFreeMemoryForTesting(std::optional<qint64> bytes);

} // namespace atlas::app
