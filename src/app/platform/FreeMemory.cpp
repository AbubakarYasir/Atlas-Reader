#include "app/platform/FreeMemory.h"

#include <atomic>
#include <limits>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace atlas::app {
namespace {
constexpr qint64 kRest = 128LL * 1024 * 1024;
std::atomic<qint64> forced{-1};

qint64 freeMemory() {
    if (const qint64 given = forced.load(); given >= 0) return given;
#ifdef Q_OS_WIN
    MEMORYSTATUSEX state{};
    state.dwLength = sizeof(state);
    if (GlobalMemoryStatusEx(&state) != 0) return static_cast<qint64>(state.ullAvailPageFile);
#endif
    return std::numeric_limits<qint64>::max();
}
} // namespace

bool memoryFor(qint64 bytes) { return freeMemory() - kRest >= bytes; }
void setFreeMemoryForTesting(std::optional<qint64> bytes) { forced = bytes.value_or(-1); }

} // namespace atlas::app
