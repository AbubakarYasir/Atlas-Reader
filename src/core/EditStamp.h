#pragma once

// Bookmarks and annotations keep their own histories. A stamp on each edit gives
// the two one order, so Undo takes back whatever was done last.

#include <atomic>
#include <cstdint>

namespace atlas {

[[nodiscard]] inline std::uint64_t nextEditStamp() noexcept {
    static std::atomic<std::uint64_t> last{0};
    return ++last;
}

} // namespace atlas
