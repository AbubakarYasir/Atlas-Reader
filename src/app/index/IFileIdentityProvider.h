#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace atlas::index {

enum class FileIdentityState {
    available,
    missing,
    inaccessible,
    unsupported,
};

struct FileIdentityResult final {
    FileIdentityState state{FileIdentityState::unsupported};
    std::string identity;
    // What tells a later scan that the file was changed; -1 when not known.
    std::int64_t sizeBytes{-1};
    std::int64_t modifiedUtcMs{-1};
    // Its content is only in the cloud: reading it would download it.
    bool cloudOnly{false};
};

class IFileIdentityProvider {
public:
    virtual ~IFileIdentityProvider() = default;

    [[nodiscard]] virtual FileIdentityResult inspect(
        const std::filesystem::path& source) const = 0;
};

} // namespace atlas::index

