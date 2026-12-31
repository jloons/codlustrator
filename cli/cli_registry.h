#pragma once

#include <span>
#include <string>
#include <string_view>

namespace codlustrator::cli {

struct FlagSpec {
    std::string_view short_name; // e.g. "-p" or ""
    std::string_view long_name;  // e.g. "--project"
    std::string_view value_desc; // e.g. "<dir>" or "" for boolean flags
    std::string_view description;
    bool repeatable = false;
};

struct CommandSpec {
    std::string_view name;
    std::string_view usage;
    std::string_view summary;
    std::string_view description;
    std::span<const FlagSpec> flags;
};

std::span<const CommandSpec> all_commands() noexcept;
const CommandSpec* find_command(std::string_view name) noexcept;
std::span<const FlagSpec> global_flags() noexcept;
bool is_flag_allowed(std::string_view cmd_name, std::string_view opt) noexcept;

std::string format_global_help(std::string_view version);
std::string format_command_help(std::string_view cmd_name);
std::string format_cli_schema();
std::string format_cli_markdown_reference();

} // namespace codlustrator::cli
