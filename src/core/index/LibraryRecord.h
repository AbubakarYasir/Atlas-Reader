#pragma once

#include "core/document/DocumentCapabilities.h"

#include <filesystem>
#include <string>

namespace atlas::index {

struct LibraryRecord final {
    std::string id;
    std::filesystem::path source;
    std::string title;
    std::string author;
    document::Availability availability{document::Availability::available};
};

} // namespace atlas::index
