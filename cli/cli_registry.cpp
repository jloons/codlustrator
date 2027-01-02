#include "cli/cli_registry.h"

#include <array>

namespace codlustrator::cli {

namespace {

constexpr std::array<FlagSpec, 8> kGlobalFlags = {{
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
    {"", "--param", "<key>=<value>", "Override a scene/template parameter (repeatable)", true},
    {"", "--palette", "<ref>", "Override active palette (e.g. @palettes/warm-paper)", false},
    {"", "--dpi", "<number>", "Override DPI for physical units (mm/cm/in/pt)", false},
    {"", "--strict", "",
     "Promote portability warnings (and bounds warnings with --check-bounds) to errors", false},
    {"", "--offline", "", "Forbid network fetches; require cached remote dependencies", false},
    {"-v", "--version", "", "Print version and exit", false},
    {"-h", "--help", "", "Show help (use '<command> --help' for command details)", false},
}};

constexpr std::array<FlagSpec, 2> kInitFlags = {{
    {"", "--force", "", "Overwrite existing project.toon if present", false},
    {"", "--no-agent", "", "Skip generating AGENTS.md and .agents/skills/codlustrator/SKILL.md",
     false},
}};

constexpr std::array<FlagSpec, 9> kCheckFlags = {{
    {"", "--all", "", "Validate all entries and every .toon file in the project", false},
    {"", "--check-bounds", "", "Warn (W410, or E410 under --strict) when nodes exceed artboard",
     false},
    {"", "--time", "<sec|ms>", "Evaluate scene at an animation timestamp", false},
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
    {"", "--param", "<key>=<value>", "Override a parameter (repeatable)", true},
    {"", "--palette", "<ref>", "Override active palette", false},
    {"", "--dpi", "<number>", "Override DPI", false},
    {"", "--strict", "",
     "Treat warnings (W310/W311/W410/W412/W414/W415/W416) as errors", false},
    {"", "--offline", "", "Forbid network fetches; require cached remote dependencies", false},
}};

constexpr std::array<FlagSpec, 16> kRenderFlags = {{
    {"-o", "--out", "<path>", "Explicit output PNG or GIF path (optional)", false},
    {"", "--all", "", "Render all entries declared in project.toon into paths.renders", false},
    {"", "--time", "<sec|ms>", "Render a single timestamp frame (e.g. 0.75s, 500ms)", false},
    {"", "--fps", "<number>", "Export animated GIF or PNG sequence at given FPS", false},
    {"", "--frames-dir", "<dir>", "Export PNG frame sequence (frame_0001.png, ...) into dir",
     false},
    {"", "--storyboard", "<cols>x<rows>",
     "Render evenly spaced timeline frames onto a single contact-sheet PNG (e.g. 4x2)", false},
    {"", "--scale", "<factor>", "Output pixel scale multiplier (default: 1.0)", false},
    {"", "--debug-anchors", "", "Overlay node bounding boxes, anchor crosshairs, and labels",
     false},
    {"", "--debug-mesh", "", "Overlay polymesh wireframes and vertex ID labels", false},
    {"", "--debug-grid", "[step]", "Overlay coordinate grid and ruler ticks (default: 50px)",
     false},
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
    {"", "--param", "<key>=<value>", "Override a parameter (repeatable)", true},
    {"", "--palette", "<ref>", "Override active palette", false},
    {"", "--dpi", "<number>", "Override DPI", false},
    {"", "--strict", "", "Treat warnings (W310/W414/W415/W416) as errors", false},
    {"", "--offline", "", "Forbid network fetches; require cached remote dependencies", false},
}};

constexpr std::array<FlagSpec, 14> kInspectFlags = {{
    {"", "--format", "<toon|json>", "Output format (default: toon)", false},
    {"", "--anchors", "",
     "Include resolved custom named anchor coordinates (declared via 'anchors:')", false},
    {"", "--details", "",
     "Include transform, fill/stroke, text line_advance_px, and curved path_length/path_overflow summaries",
     false},
    {"", "--depth", "<N>", "Limit node tree traversal depth (1 = top-level only)", false},
    {"", "--filter", "<glob>", "Filter nodes by glob/prefix on qualified ID (e.g. '*.eye*')",
     false},
    {"", "--summary", "",
     "Collapse expanded pattern/polymesh/use children into parent rows with child count", false},
    {"", "--check-bounds", "", "Warn (W410, or E410 under --strict) when nodes exceed artboard",
     false},
    {"", "--time", "<sec|ms>", "Inspect scene at an exact animation timestamp", false},
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
    {"", "--param", "<key>=<value>", "Override a parameter (repeatable)", true},
    {"", "--palette", "<ref>", "Override active palette", false},
    {"", "--dpi", "<number>", "Override DPI", false},
    {"", "--strict", "",
     "Treat warnings (W310/W311/W410/W412/W414/W415/W416) as errors", false},
    {"", "--offline", "", "Forbid network fetches; require cached remote dependencies", false},
}};

constexpr std::array<FlagSpec, 1> kDepsFlags = {{
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
}};

constexpr std::array<FlagSpec, 12> kBakeFlags = {{
    {"-o", "--out", "<path>", "Output baked .toon file path (required; never mutates source)",
     false},
    {"", "--node", "<qualified_id>", "Bake a single node/subtree as a standalone kind: component",
     false},
    {"", "--bake-strokes", "", "Materialize expanded brush strokes into concrete filled path nodes",
     false},
    {"", "--flat", "", "Emit a single monolithic .toon file instead of modular component files",
     false},
    {"", "--keep-refs", "",
     "Keep original use: refs for subcomponents proven unmodified by deformers/overrides", false},
    {"", "--time", "<sec|ms>", "Evaluate scene at an animation timestamp before baking", false},
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
    {"", "--param", "<key>=<value>", "Override a parameter (repeatable)", true},
    {"", "--palette", "<ref>", "Override active palette", false},
    {"", "--dpi", "<number>", "Override DPI", false},
    {"", "--strict", "", "Treat warnings (W310/W414/W415/W416) as errors", false},
    {"", "--offline", "", "Forbid network fetches; require cached remote dependencies", false},
}};

constexpr std::array<FlagSpec, 4> kBrushesFlags = {{
    {"", "--tag", "<tag>", "Filter brushes by tag (repeatable)", true},
    {"", "--medium", "<medium>", "Filter brushes by canonical medium", false},
    {"-p", "--project", "<dir>", "Optional project root directory (loads local & deps brushes)",
     false},
    {"", "--format", "<toon|json>", "Output format (default: toon)", false},
}};

constexpr std::array<FlagSpec, 3> kInfoFlags = {{
    {"", "--format", "<toon|json>", "Output format (default: toon)", false},
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
    {"", "--palette", "<ref>", "Override active palette (e.g. @palettes/warm-paper)", false},
}};

constexpr std::array<FlagSpec, 3> kFmtFlags = {{
    {"", "--check", "", "Check formatting without writing files (exit 1 if changes needed)",
     false},
    {"", "--fix-counts", "", "Recalculate '[N]' table and array counts from actual rows on disk",
     false},
    {"-p", "--project", "<dir>", "Project root directory (default: .)", false},
}};

constexpr std::array<FlagSpec, 0> kNoFlags = {};

constexpr std::array<CommandSpec, 11> kCommands = {{
    {"init", "codlustrator init [dir] [--force] [--no-agent]",
     "Scaffold a starter project (with .gitignore & agent skill)",
     "Scaffold a starter codlustrator project with project.toon, palettes/, art/,\n"
     ".gitignore (ignoring renders/), AGENTS.md, and .agents/skills/codlustrator/SKILL.md.",
     kInitFlags},
    {"info", "codlustrator info [entry] [--format toon|json] [-p/--project <dir>] [--palette <ref>]",
     "Inspect project metadata, entries, palettes, and declared params",
     "Print a compact, machine-readable summary (valid TOON or JSON) of project metadata,\n"
     "active palette, DPI, declared entries, artboards, timelines, top-level node counts,\n"
     "and declared params without expanding child trees or initializing ThorVG.",
     kInfoFlags},
    {"fmt", "codlustrator fmt [--check] [--fix-counts] [-p/--project <dir>] [files...]",
     "Format .toon files (2-space indent, optional --fix-counts)",
     "Format .toon files canonically with 2-space indentation while preserving '//' comments\n"
     "and single blank-line grouping. Writes files atomically (temp file + rename).\n"
     "Pass --fix-counts to recalculate '[N]' table/array row counts from actual rows on disk.\n"
     "Pass --check to exit non-zero when any file would change (CI-safe).",
     kFmtFlags},
    {"check", "codlustrator check [entry] [options]",
     "Validate project schemas, imports, params, and anchors",
     "Validate schemas, imports, parameters, fonts, and anchor constraints without\n"
     "rasterizing pixels. Uses 'entries.default' from project.toon if [entry] is omitted.\n"
     "Pass --all to validate every entry and every .toon file in the project.",
     kCheckFlags},
    {"render", "codlustrator render [entry] [options]",
     "Compile entry scene(s) to PNG, GIF, frames, or storyboard",
     "Evaluate and render an entry scene to PNG, animated GIF, PNG sequence, or storyboard.\n"
     "If -o/--out is omitted, writes to <project>/<paths.renders>/<entry>.png.\n"
     "If [entry] is omitted, renders 'entries.default' from project.toon.",
     kRenderFlags},
    {"inspect", "codlustrator inspect [entry] [options]",
     "Print evaluated bounding boxes, details, and anchors (TOON/JSON)",
     "Evaluate a scene and emit artboard metadata, hierarchical world bounding boxes,\n"
     "optional resolved named anchors, and optional transform/paint details cleanly to stdout.",
     kInspectFlags},
    {"bake", "codlustrator bake [entry] -o <out.toon> [options]",
     "Bake deformed/parametric scene or subtree to modular .toon",
     "Evaluate a scene (or --node <qualified_id> subtree) at --time and write a standalone\n"
     "non-destructive .toon file with deformed shapes, splines, composed segments, and expanded\n"
     "patterns baked into compact cubic Bezier paths (never modifies source files in-place).\n"
     "By default, preserves modular component boundaries (`use:` and multi-instance `pattern:`)\n"
     "as deduplicated `kind: component` files under `<out_stem>/`. Pass `--flat` for a single\n"
     "monolithic file, or `--keep-refs` to keep original `use:` refs for unmodified subcomponents.",
     kBakeFlags},
    {"brushes", "codlustrator brushes [options]",
     "Discover @std/brushes/*, local brushes/, and deps brushes",
     "List canonical brush mediums, tags, and matching built-in @std/brushes/*, local brushes/,\n"
     "and dependency brushes (with variant counts and recommended widths) in TOON or JSON.",
     kBrushesFlags},
    {"deps", "codlustrator deps <sync|update> [alias] [-p/--project <dir>]",
     "Sync or update remote Git dependencies and lockfile",
     "Manage remote Git dependencies declared in project.toon and pinned in codlustrator.lock.\n"
     "Subcommands:\n"
     "  sync             Fetch missing dependencies into local cache and write lockfile\n"
     "  update [alias]   Re-resolve tag(s) to latest commit(s) and update lockfile",
     kDepsFlags},
    {"guide", "codlustrator guide",
     "Print compact .toon language & AI workflow guide",
     "Print the canonical compact .toon language, CLI, and AI-agent workflow guide.", kNoFlags},
    {"schema", "codlustrator schema [topic]",
     "List schema topics (no args) or print live field tables",
     "Print the authoritative .toon schema and CLI reference directly from SchemaRegistry\n"
     "and CliRegistry. Run with no arguments to list all topics, or pass a topic (e.g.\n"
     "text, rect, clip, effects, gradients, style, cli, expr) for full field tables.",
     kNoFlags},
}};

std::string format_flag_label(const FlagSpec& f) {
    std::string label;
    if (!f.short_name.empty() && f.short_name != f.long_name) {
        label += std::string(f.short_name) + ", ";
    }
    label += std::string(f.long_name);
    if (!f.value_desc.empty()) {
        label += " " + std::string(f.value_desc);
    }
    return label;
}

} // namespace

std::span<const CommandSpec> all_commands() noexcept {
    return kCommands;
}

const CommandSpec* find_command(std::string_view name) noexcept {
    for (const auto& c : kCommands) {
        if (c.name == name) return &c;
    }
    return nullptr;
}

std::span<const FlagSpec> global_flags() noexcept {
    return kGlobalFlags;
}

bool is_flag_allowed(std::string_view cmd_name, std::string_view opt) noexcept {
    if (opt == "-h" || opt == "--help") return true;
    const CommandSpec* cmd = find_command(cmd_name);
    if (!cmd) return false;
    for (const auto& f : cmd->flags) {
        if (opt == f.long_name || (!f.short_name.empty() && opt == f.short_name)) {
            return true;
        }
    }
    return false;
}

std::string format_global_help(std::string_view version) {
    std::string out;
    out += "codlustrator " + std::string(version) + " — Vector Graphics as Code\n\n";
    out += "Usage:\n  codlustrator <command> [options]\n\nCommands:\n";
    for (const auto& c : kCommands) {
        std::string col = "  " + std::string(c.name);
        while (col.size() < 26) col.push_back(' ');
        out += col + std::string(c.summary) + "\n";
    }
    out += "\nCommon options:\n";
    for (const auto& f : kGlobalFlags) {
        std::string col = "  " + format_flag_label(f);
        while (col.size() < 26) col.push_back(' ');
        out += col + std::string(f.description) + "\n";
    }
    return out;
}

std::string format_command_help(std::string_view cmd_name) {
    const CommandSpec* c = find_command(cmd_name);
    if (!c) return format_global_help("");
    std::string out;
    out += "Usage: " + std::string(c->usage) + "\n\n";
    out += std::string(c->description) + "\n";
    if (!c->flags.empty()) {
        out += "\nOptions:\n";
        for (const auto& f : c->flags) {
            std::string col = "  " + format_flag_label(f);
            while (col.size() < 28) col.push_back(' ');
            out += col + std::string(f.description) + "\n";
        }
    }
    return out;
}

std::string format_cli_schema() {
    std::string out = "## CLI Commands & Flags\n\n";
    out += format_cli_markdown_reference();
    return out;
}

std::string format_cli_markdown_reference() {
    std::string out;
    out += "| Command | Usage | Options | Purpose |\n";
    out += "| --- | --- | --- | --- |\n";
    for (const auto& c : kCommands) {
        std::string opts;
        for (size_t i = 0; i < c.flags.size(); ++i) {
            if (i > 0) opts += ", ";
            opts += "`" + std::string(c.flags[i].long_name) + "`";
        }
        if (opts.empty()) opts = "—";
        out += "| `" + std::string(c.name) + "` | `" + std::string(c.usage) + "` | " + opts +
               " | " + std::string(c.summary) + " |\n";
    }
    return out;
}

} // namespace codlustrator::cli
