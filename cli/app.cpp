#include "cli/app.h"

#include "common/version.h"
#include "eval/evaluator.h"
#include "inspect/inspector.h"
#include "loader/project_loader.h"
#include "render/renderer.h"
#include "render/session.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace codelustrator::cli {

namespace fs = std::filesystem;

namespace {

void print_usage(std::ostream& out) {
    out << "codelustrator " << version_string() << " — Vector Graphics as Code\n\n"
        << "Usage:\n"
        << "  codelustrator <command> [options]\n\n"
        << "Commands:\n"
        << "  init [dir]              Scaffold a starter codelustrator project\n"
        << "  check [entry]           Validate project schemas, imports, params, and anchors\n"
        << "  render [entry] -o FILE  Evaluate and render an entry scene to PNG\n"
        << "  inspect [entry]         Print evaluated bounding boxes and anchors (TOON/JSON)\n\n"
        << "Common options:\n"
        << "  -p, --project <dir>     Project root directory (default: .)\n"
        << "  --param <key>=<value>   Override a scene/template parameter (repeatable)\n"
        << "  --palette <ref>         Override active palette (e.g. @palettes/warm-paper)\n"
        << "  --dpi <number>          Override DPI for physical units (mm/cm/in/pt)\n"
        << "  --strict                Promote portability warnings (e.g. system fonts) to errors\n"
        << "  -v, --version           Print version and exit\n"
        << "  -h, --help              Show this help message\n";
}

bool parse_positive_double(std::string_view sv, double& out) {
    if (sv.empty()) return false;
    std::string tmp(sv);
    char* end = nullptr;
    const double v = std::strtod(tmp.c_str(), &end);
    if (end != tmp.c_str() + tmp.size() || !std::isfinite(v) || v <= 0.0) {
        return false;
    }
    out = v;
    return true;
}

bool write_text_file(const fs::path& path, std::string_view content) {
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) return false;
    }
    std::ofstream f(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return false;
    f.write(content.data(), static_cast<std::streamsize>(content.size()));
    return f.good();
}

int cmd_init(const std::vector<std::string_view>& args, std::ostream& out, std::ostream& err) {
    fs::path target_dir = ".";
    bool force = false;
    bool has_dir = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--force") {
            force = true;
        } else if (a == "-h" || a == "--help") {
            out << "Usage: codelustrator init [dir] [--force]\n";
            return 0;
        } else if (a.starts_with("-")) {
            err << "error: unknown option '" << a << "' for 'init'\n";
            return 2;
        } else if (!has_dir) {
            target_dir = fs::path(a);
            has_dir = true;
        } else {
            err << "error: unexpected positional argument '" << a << "'\n";
            return 2;
        }
    }

    const fs::path manifest_path = target_dir / "project.toon";
    std::error_code ec;
    if (fs::exists(manifest_path, ec) && !force) {
        err << "error: '" << manifest_path.string()
            << "' already exists (pass --force to overwrite)\n";
        return 2;
    }

    fs::create_directories(target_dir / "fonts", ec);
    fs::create_directories(target_dir / "styles", ec);

    const std::string project_name =
        (target_dir == "." || target_dir.filename().empty()) ? "starter-project"
                                                             : target_dir.filename().string();

    const std::string manifest_src =
        "// codelustrator project manifest\n"
        "name: " +
        project_name +
        "\n"
        "version: 0.1.0\n\n"
        "paths:\n"
        "  art: art\n"
        "  palettes: palettes\n"
        "  styles: styles\n"
        "  fonts: fonts\n\n"
        "defaults:\n"
        "  dpi: 96\n"
        "  palette: @palettes/default\n\n"
        "deps:\n"
        "  // Add local or remote dependencies here\n\n"
        "entries:\n"
        "  default: @art/main\n";

    const char* palette_src =
        "// Starter color palette\n"
        "kind: palette\n"
        "colors[5]{id,value}:\n"
        "  bg,#101426\n"
        "  surface,#1d2440\n"
        "  primary,#ff4d8d\n"
        "  accent,#38e8ff\n"
        "  text,#f5f7ff\n";

    const char* main_scene_src =
        "// Starter scene\n"
        "kind: scene\n"
        "artboard:\n"
        "  width: 800px\n"
        "  height: 600px\n"
        "  background: $palette.bg\n\n"
        "nodes:\n"
        "  - id: card\n"
        "    type: rect\n"
        "    x: 10%\n"
        "    y: 12%\n"
        "    width: 80%\n"
        "    height: 76%\n"
        "    rx: 24px\n"
        "    fill: $palette.surface\n"
        "    stroke:\n"
        "      color: \"alpha($palette.accent, 0.45)\"\n"
        "      width: 2px\n"
        "    anchors:\n"
        "      badge_pin: [50%, 50%]\n"
        "  - id: emblem\n"
        "    type: circle\n"
        "    r: 64px\n"
        "    fill: $palette.primary\n"
        "    pin:\n"
        "      self: center\n"
        "      target: card.badge_pin\n";

    if (!write_text_file(manifest_path, manifest_src) ||
        !write_text_file(target_dir / "palettes" / "default.toon", palette_src) ||
        !write_text_file(target_dir / "art" / "main.toon", main_scene_src)) {
        err << "error: failed to write starter project files in '" << target_dir.string() << "'\n";
        return 2;
    }

    out << "initialized codelustrator project in " << target_dir.string() << "\n";
    return 0;
}

struct CommonArgs {
    fs::path project_dir = ".";
    std::string entry;
    eval::EvalOptions eval_opts;
    fs::path output_path;
    double render_scale = 1.0;
    inspect::InspectFormat inspect_format = inspect::InspectFormat::Toon;
    bool include_anchors = false;
    bool show_help = false;
};

int parse_eval_args(std::string_view cmd, const std::vector<std::string_view>& args,
                    CommonArgs& out_args, std::ostream& err) {
    auto next_val = [&](size_t& idx, std::string_view flag, std::string_view& val) -> bool {
        const size_t eq = flag.find('=');
        if (eq != std::string_view::npos) {
            val = flag.substr(eq + 1);
            return true;
        }
        if (idx + 1 >= args.size()) {
            err << "error: missing value for option '" << flag << "'\n";
            return false;
        }
        val = args[++idx];
        return true;
    };

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const size_t eq = a.find('=');
        const std::string_view opt = (eq == std::string_view::npos) ? a : a.substr(0, eq);

        if (opt == "-h" || opt == "--help") {
            out_args.show_help = true;
            return 0;
        }
        if (opt == "-p" || opt == "--project") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            out_args.project_dir = fs::path(val);
        } else if (opt == "--palette") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            out_args.eval_opts.palette_override = std::string(val);
        } else if (opt == "--dpi") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            double dpi = 0.0;
            if (!parse_positive_double(val, dpi)) {
                err << "error: invalid --dpi value '" << val << "' (expected positive number)\n";
                return 2;
            }
            out_args.eval_opts.dpi_override = dpi;
        } else if (opt == "--param") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            const size_t peq = val.find('=');
            if (peq == std::string_view::npos || peq == 0) {
                err << "error: --param expects '<key>=<value>', got '" << val << "'\n";
                return 2;
            }
            out_args.eval_opts.param_overrides.emplace_back(std::string(val.substr(0, peq)),
                                                            std::string(val.substr(peq + 1)));
        } else if (opt == "--strict") {
            out_args.eval_opts.strict = true;
        } else if (cmd == "render" && (opt == "-o" || opt == "--out")) {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            out_args.output_path = fs::path(val);
        } else if (cmd == "render" && opt == "--scale") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            double scale = 0.0;
            if (!parse_positive_double(val, scale)) {
                err << "error: invalid --scale value '" << val << "' (expected positive number)\n";
                return 2;
            }
            out_args.render_scale = scale;
        } else if (cmd == "inspect" && opt == "--format") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            if (val == "toon") {
                out_args.inspect_format = inspect::InspectFormat::Toon;
            } else if (val == "json") {
                out_args.inspect_format = inspect::InspectFormat::Json;
            } else {
                err << "error: unknown --format '" << val << "' (expected 'toon' or 'json')\n";
                return 2;
            }
        } else if (cmd == "inspect" && opt == "--anchors") {
            out_args.include_anchors = true;
        } else if (a.starts_with("-")) {
            err << "error: unknown option '" << a << "' for '" << cmd << "'\n";
            return 2;
        } else if (out_args.entry.empty()) {
            out_args.entry = std::string(a);
        } else {
            err << "error: unexpected positional argument '" << a << "'\n";
            return 2;
        }
    }

    if (cmd == "render" && out_args.output_path.empty()) {
        err << "error: 'render' requires -o / --out <output.png>\n";
        return 2;
    }

    out_args.eval_opts.entry = out_args.entry;
    return 0;
}

void emit_diagnostics(const Diagnostics& diags, std::ostream& err) {
    if (!diags.empty()) {
        err << diags.format_all() << "\n";
    }
}

int run_pipeline(std::string_view cmd, const CommonArgs& parsed, std::ostream& out,
                 std::ostream& err) {
    auto loaded = loader::load_project(parsed.project_dir);
    emit_diagnostics(loaded.diagnostics(), err);
    if (!loaded.ok()) {
        return 1;
    }

    render::RenderSession session;
    if (!session.is_ready()) {
        err << "error[E500]: failed to initialize ThorVG render session\n";
        return 1;
    }

    eval::EvalOptions eval_opts = parsed.eval_opts;
    eval_opts.text_measurer = &session.text_measurer();

    auto evaluated = eval::evaluate_project(loaded.value(), eval_opts);
    emit_diagnostics(evaluated.diagnostics(), err);
    if (!evaluated.ok()) {
        return 1;
    }

    const auto& scene = evaluated.value();

    if (cmd == "check") {
        const long w = std::lround(scene.artboard_w);
        const long h = std::lround(scene.artboard_h);
        out << "ok: " << loaded.value().manifest.name << " (" << w << "x" << h << "px @ "
            << scene.dpi << "dpi)\n";
        return 0;
    }

    if (cmd == "inspect") {
        inspect::InspectOptions iopts;
        iopts.format = parsed.inspect_format;
        iopts.include_anchors = parsed.include_anchors;
        out << inspect::inspect_scene(scene, iopts);
        return 0;
    }

    if (cmd == "render") {
        render::RenderOptions ropts;
        ropts.scale = parsed.render_scale;
        auto rendered = render::render_scene_to_png(session, scene, parsed.output_path, ropts);
        emit_diagnostics(rendered.diagnostics(), err);
        if (!rendered.ok()) {
            return 1;
        }
        const long w = std::max<long>(1L, std::lround(scene.artboard_w * parsed.render_scale));
        const long h = std::max<long>(1L, std::lround(scene.artboard_h * parsed.render_scale));
        out << "rendered " << parsed.output_path.string() << " (" << w << "x" << h << "px)\n";
        return 0;
    }

    return 2;
}

} // namespace

int run(int argc, const char* const* argv, std::ostream& out, std::ostream& err) {
    if (argc <= 1) {
        print_usage(out);
        return 0;
    }

    // Allow global --project / -p before the subcommand as well as after it.
    std::string_view subcmd;
    std::vector<std::string_view> rest;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (subcmd.empty()) {
            if (arg == "-h" || arg == "--help") {
                print_usage(out);
                return 0;
            }
            if (arg == "-v" || arg == "--version") {
                out << "codelustrator " << version_string() << "\n";
                return 0;
            }
            if (arg == "-p" || arg == "--project") {
                rest.push_back(arg);
                if (i + 1 < argc) {
                    rest.emplace_back(argv[++i]);
                }
                continue;
            }
            if (arg.starts_with("--project=")) {
                rest.push_back(arg);
                continue;
            }
            subcmd = arg;
        } else {
            rest.push_back(arg);
        }
    }

    if (subcmd.empty()) {
        print_usage(out);
        return 0;
    }

    if (subcmd == "init") {
        return cmd_init(rest, out, err);
    }

    if (subcmd == "check" || subcmd == "render" || subcmd == "inspect") {
        CommonArgs parsed;
        const int parse_rc = parse_eval_args(subcmd, rest, parsed, err);
        if (parse_rc != 0) {
            return parse_rc;
        }
        if (parsed.show_help) {
            print_usage(out);
            return 0;
        }
        return run_pipeline(subcmd, parsed, out, err);
    }

    err << "error: unknown command '" << subcmd << "'\n";
    print_usage(err);
    return 2;
}

} // namespace codelustrator::cli
