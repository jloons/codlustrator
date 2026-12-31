#include "common/version.h"

#ifndef CODLUSTRATOR_VERSION
#define CODLUSTRATOR_VERSION "0.0.0-unknown"
#endif

namespace codlustrator {

std::string_view version_string() noexcept {
    return CODLUSTRATOR_VERSION;
}

} // namespace codlustrator
