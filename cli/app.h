#pragma once

#include <ostream>

namespace codelustrator::cli {

// Exit codes:
//   0 = success
//   1 = project validation / evaluation / rendering error
//   2 = CLI usage or I/O error
int run(int argc, const char* const* argv, std::ostream& out, std::ostream& err);

} // namespace codelustrator::cli
