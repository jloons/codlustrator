#include "cli/app.h"
#include "cli/cli_registry.h"
#include "ir/schema_registry.h"
#include "toon/parser.h"

#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace codlustrator;

namespace {

std::filesystem::path repo_root() {
    return std::filesystem::path(CODLUSTRATOR_REPO_ROOT);
}

std::string read_file_text(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::in | std::ios::binary);
    REQUIRE_MESSAGE(f.is_open(), "failed to open file: " << p.string());
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int invoke_cli(const std::vector<std::string>& args, std::string& out_str, std::string& err_str) {
    std::vector<const char*> argv;
    argv.reserve(args.size() + 1);
    argv.push_back("codlustrator");
    for (const auto& a : args) argv.push_back(a.c_str());
    std::ostringstream out;
    std::ostringstream err;
    const int rc = cli::run(static_cast<int>(argv.size()), argv.data(), out, err);
    out_str = out.str();
    err_str = err.str();
    return rc;
}

std::vector<std::pair<size_t, std::string>> extract_toon_fences(const std::string& md) {
    std::vector<std::pair<size_t, std::string>> blocks;
    std::istringstream iss(md);
    std::string line;
    size_t line_no = 0;
    bool in_toon = false;
    size_t start_line = 0;
    std::string cur;

    while (std::getline(iss, line)) {
        ++line_no;
        if (!in_toon) {
            if (line == "```toon" || line == "```toon\r") {
                in_toon = true;
                start_line = line_no + 1;
                cur.clear();
            }
        } else {
            if (line == "```" || line == "```\r") {
                in_toon = false;
                blocks.emplace_back(start_line, cur);
            } else {
                cur += line;
                cur.push_back('\n');
            }
        }
    }
    return blocks;
}

} // namespace

TEST_CASE("Anti-drift: SchemaRegistry coverage in SKILL.md and live `codlustrator schema`") {
    const std::string skill_md =
        read_file_text(repo_root() / "skills" / "codlustrator" / "SKILL.md");

    // 1. Every entity kind, node type, gradient type, effect type, mask method, blend mode, and expr function
    for (std::string_view k : ir::all_entity_kinds()) {
        CHECK_MESSAGE(skill_md.find(k) != std::string::npos,
                      "missing entity kind in SKILL.md: " << k);
    }
    for (std::string_view nt : ir::all_node_types()) {
        CHECK_MESSAGE(skill_md.find(nt) != std::string::npos,
                      "missing node type in SKILL.md: " << nt);
        const ir::ObjectSchema* schema = ir::node_schema(nt);
        REQUIRE(schema != nullptr);
        for (const auto& f : schema->fields) {
            CHECK_MESSAGE(skill_md.find(f.name) != std::string::npos,
                          "missing field '" << f.name << "' of node '" << nt << "' in SKILL.md");
        }
    }
    for (std::string_view gt : ir::all_gradient_types()) {
        CHECK_MESSAGE(skill_md.find(gt) != std::string::npos,
                      "missing gradient type in SKILL.md: " << gt);
    }
    for (std::string_view et : ir::all_effect_types()) {
        CHECK_MESSAGE(skill_md.find(et) != std::string::npos,
                      "missing effect type in SKILL.md: " << et);
    }
    for (std::string_view mm : ir::all_mask_methods()) {
        CHECK_MESSAGE(skill_md.find(mm) != std::string::npos,
                      "missing mask method in SKILL.md: " << mm);
    }
    for (std::string_view bm : ir::all_blend_modes()) {
        CHECK_MESSAGE(skill_md.find(bm) != std::string::npos,
                      "missing blend mode in SKILL.md: " << bm);
    }
    for (std::string_view fn : ir::all_expression_functions()) {
        CHECK_MESSAGE(skill_md.find(fn) != std::string::npos,
                      "missing expression function in SKILL.md: " << fn);
    }

    // 2. Live `codlustrator schema` and every registered topic succeed
    std::string out, err;
    REQUIRE(invoke_cli({"schema"}, out, err) == 0);
    CHECK(!out.empty());
    for (std::string_view topic : ir::all_schema_topics()) {
        REQUIRE_MESSAGE(invoke_cli({"schema", std::string(topic)}, out, err) == 0,
                        "schema topic failed: " << topic << " err=" << err);
        CHECK(!out.empty());
    }
}

TEST_CASE("Anti-drift: CliRegistry coverage in --help, SKILL.md, and cli/docs/cli.md") {
    const std::string skill_md =
        read_file_text(repo_root() / "skills" / "codlustrator" / "SKILL.md");
    const std::string cli_doc = read_file_text(repo_root() / "cli" / "docs" / "cli.md");

    std::string global_help, err;
    REQUIRE(invoke_cli({"--help"}, global_help, err) == 0);

    for (const auto& cmd : cli::all_commands()) {
        CHECK_MESSAGE(global_help.find(cmd.name) != std::string::npos,
                      "command missing from --help: " << cmd.name);
        CHECK_MESSAGE(skill_md.find(cmd.name) != std::string::npos,
                      "command missing from SKILL.md: " << cmd.name);
        CHECK_MESSAGE(cli_doc.find(cmd.name) != std::string::npos,
                      "command missing from cli/docs/cli.md: " << cmd.name);

        std::string cmd_help;
        REQUIRE(invoke_cli({std::string(cmd.name), "--help"}, cmd_help, err) == 0);
        for (const auto& flag : cmd.flags) {
            CHECK_MESSAGE(cmd_help.find(flag.long_name) != std::string::npos,
                          "flag '" << flag.long_name << "' missing from '" << cmd.name
                                   << " --help'");
            CHECK_MESSAGE(skill_md.find(flag.long_name) != std::string::npos,
                          "flag '" << flag.long_name << "' missing from SKILL.md");
            CHECK_MESSAGE(cli_doc.find(flag.long_name) != std::string::npos,
                          "flag '" << flag.long_name << "' missing from cli/docs/cli.md");
        }
    }
}

TEST_CASE("Anti-drift: Every ```toon fenced block in SKILL.md and docs/language.md parses cleanly") {
    const std::vector<std::filesystem::path> doc_files = {
        repo_root() / "skills" / "codlustrator" / "SKILL.md",
        repo_root() / "docs" / "language.md",
    };

    for (const auto& p : doc_files) {
        const std::string text = read_file_text(p);
        const auto blocks = extract_toon_fences(text);
        for (const auto& [line_no, src] : blocks) {
            auto parsed = toon::parse_string(src, p.filename().string() + ":" +
                                                      std::to_string(line_no));
            INFO("Doc block at " << p.string() << ":" << line_no << "\n"
                                 << parsed.diagnostics().format_all());
            CHECK(parsed.ok());
        }
    }
}
