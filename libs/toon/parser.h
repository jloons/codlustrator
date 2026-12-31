#pragma once

#include "common/result.h"
#include "toon/doc_node.h"

#include <filesystem>
#include <string_view>

namespace codelustrator::toon {

Result<DocNode> parse_string(std::string_view source, std::string_view filename);
Result<DocNode> parse_file(const std::filesystem::path& path);

} // namespace codelustrator::toon
