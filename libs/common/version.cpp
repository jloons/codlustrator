#include "common/version.h"

namespace codlustrator {

std::string_view version_string() noexcept {
    return kVersion;
}

} // namespace codlustrator
