#include "cli/app.h"

#include "bake/baker.h"
#include "cli/cli_registry.h"
#include "common/version.h"
#include "embedded_guides.h"
#include "eval/evaluator.h"
#include "inspect/inspector.h"
#include "ir/brush_catalog.h"
#include "schema/registry.h"
#include "loader/project_loader.h"
#include "pkg/package_manager.h"
#include "render/renderer.h"
#include "render/session.h"
#include "toon/formatter.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace codlustrator::cli {

namespace fs = std::filesystem;

namespace {

void print_usage(std::ostream& out) {
    out << format_global_help(version_string());
}

void print_subcommand_help(std::string_view cmd, std::ostream& out) {
    if (find_command(cmd)) {
        out << format_command_help(cmd);
    } else {
        print_usage(out);
    }
}

bool parse_storyboard_grid(std::string_view sv, uint32_t& out_cols, uint32_t& out_rows) {
    const size_t x = sv.find_first_of("xX");
    if (x == std::string_view::npos || x == 0 || x + 1 >= sv.size()) return false;
    auto parse_u32 = [](std::string_view s, uint32_t& val) -> bool {
        if (s.empty()) return false;
        uint32_t v = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return false;
            v = v * 10u + static_cast<uint32_t>(c - '0');
            if (v > 64u) return false;
        }
        if (v == 0u) return false;
        val = v;
        return true;
    };
    uint32_t c = 0, r = 0;
    if (!parse_u32(sv.substr(0, x), c) || !parse_u32(sv.substr(x + 1), r)) return false;
    if (c * r > 64u) return false;
    out_cols = c;
    out_rows = r;
    return true;
}

bool parse_time_arg(std::string_view sv, double& out) {
    if (sv.empty()) return false;
    double scale = 1.0;
    if (sv.size() > 2 && sv.substr(sv.size() - 2) == "ms") {
        scale = 0.001;
        sv.remove_suffix(2);
    } else if (sv.size() > 1 && sv.back() == 's') {
        sv.remove_suffix(1);
    }
    if (sv.empty()) return false;
    std::string tmp(sv);
    char* end = nullptr;
    const double v = std::strtod(tmp.c_str(), &end);
    if (end != tmp.c_str() + tmp.size() || !std::isfinite(v) || v < 0.0) {
        return false;
    }
    out = v * scale;
    return true;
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

bool parse_positive_size(std::string_view sv, size_t& out) {
    if (sv.empty()) return false;
    size_t v = 0;
    for (char c : sv) {
        if (c < '0' || c > '9') return false;
        v = v * 10u + static_cast<size_t>(c - '0');
        if (v > 100000u) return false;
    }
    if (v == 0u) return false;
    out = v;
    return true;
}

bool parse_grid_step(std::string_view sv, double& out) {
    if (sv.size() > 2 && sv.substr(sv.size() - 2) == "px") {
        sv.remove_suffix(2);
    }
    return parse_positive_double(sv, out);
}

bool write_text_file_atomic(const fs::path& path, std::string_view content) {
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) return false;
    }
    const fs::path tmp_path = path.string() + ".codlustrator_tmp";
    {
        std::ofstream f(tmp_path, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return false;
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!f.good()) {
            f.close();
            fs::remove(tmp_path, ec);
            return false;
        }
    }
    fs::rename(tmp_path, path, ec);
    if (ec) {
        fs::remove(tmp_path, ec);
        return false;
    }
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

std::string derive_output_stem(const ir::ManifestIR& manifest, std::string_view requested_entry) {
    std::string ref;
    if (requested_entry.empty()) {
        for (const auto& e : manifest.entries) {
            if (e.key == "default") {
                ref = e.value;
                break;
            }
        }
        if (ref.empty()) return "default";
    } else {
        // If requested_entry matches an entry key in project.toon, use that clean entry key.
        for (const auto& e : manifest.entries) {
            if (e.key == requested_entry) {
                return e.key;
            }
        }
        ref = std::string(requested_entry);
    }

    // Extract filename stem from '@art/foo/bar' or './bar.toon' or 'bar'.
    fs::path p(ref);
    std::string stem = p.stem().string();
    return stem.empty() ? "output" : stem;
}

int cmd_init(const std::vector<std::string_view>& args, std::ostream& out, std::ostream& err) {
    fs::path target_dir = ".";
    bool force = false;
    bool include_agent = true;
    bool has_dir = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a.starts_with("-") && !is_flag_allowed("init", a)) {
            err << "error: unknown option '" << a << "' for 'init'\n";
            return 2;
        }
        if (a == "--force") {
            force = true;
        } else if (a == "--no-agent") {
            include_agent = false;
        } else if (a == "-h" || a == "--help") {
            print_subcommand_help("init", out);
            return 0;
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
    fs::create_directories(target_dir / "brushes", ec);
    fs::create_directories(target_dir / "assets", ec);

    const std::string project_name =
        (target_dir == "." || target_dir.filename().empty()) ? "starter-project"
                                                             : target_dir.filename().string();

    const std::string manifest_src =
        "// codlustrator project manifest\n"
        "name: " +
        project_name +
        "\n"
        "version: 0.1.0\n\n"
        "paths:\n"
        "  art: art\n"
        "  palettes: palettes\n"
        "  styles: styles\n"
        "  brushes: brushes\n"
        "  fonts: fonts\n"
        "  assets: assets\n"
        "  renders: renders\n\n"
        "defaults:\n"
        "  dpi: 96\n"
        "  palette: @palettes/default\n\n"
        "deps:\n"
        "  // Add local or remote dependencies here\n\n"
        "entries:\n"
        "  default: @art/main\n";

    const char* gitignore_src =
        "# Generated codlustrator renders\n"
        "/renders/\n";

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

    bool ok = write_text_file(manifest_path, manifest_src) &&
              write_text_file(target_dir / ".gitignore", gitignore_src) &&
              write_text_file(target_dir / "palettes" / "default.toon", palette_src) &&
              write_text_file(target_dir / "art" / "main.toon", main_scene_src);

    if (ok && include_agent) {
        ok = write_text_file(target_dir / "AGENTS.md", embedded::agents_md()) &&
             write_text_file(target_dir / ".agents" / "skills" / "codlustrator" / "SKILL.md",
                             embedded::skill_md());
    }

    if (!ok) {
        err << "error: failed to write starter project files in '" << target_dir.string() << "'\n";
        return 2;
    }

    out << "initialized codlustrator project in " << target_dir.string() << "\n";
    return 0;
}

struct CommonArgs {
    fs::path project_dir = ".";
    std::string entry;
    eval::EvalOptions eval_opts;
    fs::path output_path;
    fs::path frames_dir;
    bool render_all = false;
    bool check_all = false;
    bool check_bounds = false;
    bool has_time = false;
    std::optional<double> fps;
    std::optional<std::pair<uint32_t, uint32_t>> storyboard;
    double render_scale = 1.0;
    bool scale_explicit = false;
    inspect::InspectFormat inspect_format = inspect::InspectFormat::Toon;
    bool include_anchors = false;
    bool include_details = false;
    size_t inspect_max_depth = 0;
    std::string inspect_filter;
    bool inspect_summary = false;
    std::optional<std::string> bake_node_id;
    bool bake_strokes = false;
    bool bake_flat = false;
    bool bake_keep_refs = false;
    render::DebugOverlayOptions debug_overlays;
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

        if (a.starts_with("-") && !is_flag_allowed(cmd, opt)) {
            err << "error: unknown option '" << a << "' for '" << cmd << "'\n";
            return 2;
        }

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
        } else if (opt == "--offline") {
            out_args.eval_opts.offline = true;
        } else if (opt == "--time") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            double t = 0.0;
            if (!parse_time_arg(val, t)) {
                err << "error: invalid --time value '" << val << "' (e.g. 0.75s, 500ms)\n";
                return 2;
            }
            out_args.eval_opts.time_sec = t;
            out_args.has_time = true;
        } else if (cmd == "check" && opt == "--all") {
            out_args.check_all = true;
        } else if ((cmd == "check" || cmd == "inspect") && opt == "--check-bounds") {
            out_args.check_bounds = true;
        } else if ((cmd == "render" || cmd == "bake") && (opt == "-o" || opt == "--out")) {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            out_args.output_path = fs::path(val);
        } else if (cmd == "bake" && opt == "--node") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            out_args.bake_node_id = std::string(val);
        } else if (cmd == "bake" && opt == "--bake-strokes") {
            out_args.bake_strokes = true;
        } else if (cmd == "bake" && opt == "--flat") {
            out_args.bake_flat = true;
        } else if (cmd == "bake" && opt == "--keep-refs") {
            out_args.bake_keep_refs = true;
        } else if (cmd == "render" && opt == "--fps") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            double f = 0.0;
            if (!parse_positive_double(val, f)) {
                err << "error: invalid --fps value '" << val << "' (expected positive number)\n";
                return 2;
            }
            out_args.fps = f;
        } else if (cmd == "render" && opt == "--frames-dir") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            out_args.frames_dir = fs::path(val);
        } else if (cmd == "render" && opt == "--storyboard") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            uint32_t cols = 0, rows = 0;
            if (!parse_storyboard_grid(val, cols, rows)) {
                err << "error: invalid --storyboard value '" << val
                    << "' (expected <cols>x<rows>, e.g. 4x2, max 64 cells)\n";
                return 2;
            }
            out_args.storyboard = std::make_pair(cols, rows);
        } else if (cmd == "render" && opt == "--all") {
            out_args.render_all = true;
        } else if (cmd == "render" && opt == "--scale") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            double scale = 0.0;
            if (!parse_positive_double(val, scale)) {
                err << "error: invalid --scale value '" << val << "' (expected positive number)\n";
                return 2;
            }
            out_args.render_scale = scale;
            out_args.scale_explicit = true;
        } else if (cmd == "render" && opt == "--debug-anchors") {
            out_args.debug_overlays.anchors = true;
        } else if (cmd == "render" && opt == "--debug-mesh") {
            out_args.debug_overlays.mesh = true;
        } else if (cmd == "render" && opt == "--debug-grid") {
            out_args.debug_overlays.grid = true;
            if (eq != std::string_view::npos) {
                const std::string_view val = a.substr(eq + 1);
                double step = 50.0;
                if (!parse_grid_step(val, step)) {
                    err << "error: invalid --debug-grid step '" << val
                        << "' (expected positive number, e.g. 50 or 100px)\n";
                    return 2;
                }
                out_args.debug_overlays.grid_step_px = step;
            } else if (i + 1 < args.size() && !args[i + 1].starts_with("-")) {
                double step = 50.0;
                if (parse_grid_step(args[i + 1], step)) {
                    out_args.debug_overlays.grid_step_px = step;
                    ++i;
                }
            }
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
        } else if (cmd == "inspect" && opt == "--details") {
            out_args.include_details = true;
        } else if (cmd == "inspect" && opt == "--depth") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            size_t depth = 0;
            if (!parse_positive_size(val, depth)) {
                err << "error: invalid --depth value '" << val
                    << "' (expected positive integer >= 1)\n";
                return 2;
            }
            out_args.inspect_max_depth = depth;
        } else if (cmd == "inspect" && opt == "--filter") {
            std::string_view val;
            if (!next_val(i, a, val)) return 2;
            out_args.inspect_filter = std::string(val);
        } else if (cmd == "inspect" && opt == "--summary") {
            out_args.inspect_summary = true;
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

    if (cmd == "check" && out_args.check_all && !out_args.entry.empty()) {
        err << "error: '--all' cannot be combined with an explicit [entry]\n";
        return 2;
    }
    if (cmd == "render" && out_args.render_all) {
        if (!out_args.output_path.empty()) {
            err << "error: '--all' cannot be combined with -o / --out\n";
            return 2;
        }
        if (!out_args.entry.empty()) {
            err << "error: '--all' cannot be combined with an explicit [entry]\n";
            return 2;
        }
        if (out_args.fps.has_value() || !out_args.frames_dir.empty()) {
            err << "error: '--all' cannot be combined with '--fps' or '--frames-dir'\n";
            return 2;
        }
    }
    if (cmd == "render" && out_args.storyboard.has_value()) {
        if (out_args.render_all || out_args.has_time || out_args.fps.has_value() ||
            !out_args.frames_dir.empty()) {
            err << "error: '--storyboard' cannot be combined with '--all', '--time', '--fps', or "
                   "'--frames-dir'\n";
            return 2;
        }
    }
    if (cmd == "render" && out_args.has_time &&
        (out_args.fps.has_value() || !out_args.frames_dir.empty())) {
        err << "error: '--time' cannot be combined with '--fps' or '--frames-dir'\n";
        return 2;
    }

    if (cmd == "bake" && out_args.output_path.empty()) {
        err << "error: 'bake' requires '-o <out.toon>' (non-destructive output path)\n";
        return 2;
    }
    if (cmd == "bake" && out_args.bake_flat && out_args.bake_keep_refs) {
        err << "error: '--flat' cannot be combined with '--keep-refs'\n";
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

int render_single_entry(const ir::ProjectIR& project, const render::RenderSession& session,
                        const CommonArgs& parsed, const std::string& entry_override,
                        const fs::path& out_path, std::ostream& out, std::ostream& err) {
    eval::EvalOptions eval_opts = parsed.eval_opts;
    eval_opts.entry = entry_override;
    eval_opts.text_measurer = &session.text_measurer();
    eval_opts.image_prober = &session.image_prober();

    auto evaluated = eval::evaluate_project(project, eval_opts);
    emit_diagnostics(evaluated.diagnostics(), err);
    if (!evaluated.ok()) {
        return 1;
    }

    const auto& scene = evaluated.value();
    render::RenderOptions ropts;
    ropts.scale = parsed.render_scale;
    ropts.debug = parsed.debug_overlays;
    auto rendered = render::render_scene_to_png(session, scene, out_path, ropts);
    emit_diagnostics(rendered.diagnostics(), err);
    if (!rendered.ok()) {
        return 1;
    }

    const long w = std::max<long>(1L, std::lround(scene.artboard_w * parsed.render_scale));
    const long h = std::max<long>(1L, std::lround(scene.artboard_h * parsed.render_scale));
    out << "rendered " << out_path.string() << " (" << w << "x" << h << "px)\n";
    return 0;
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

    const ir::ProjectIR& project = loaded.value();

    if (cmd == "render") {
        const fs::path renders_dir = parsed.project_dir / project.manifest.paths.renders;

        // Animation storyboard contact-sheet PNG (--storyboard WxH)
        if (parsed.storyboard.has_value()) {
            const fs::path dest =
                parsed.output_path.empty()
                    ? (renders_dir /
                       (derive_output_stem(project.manifest, parsed.entry) + "_storyboard.png"))
                    : parsed.output_path;
            render::StoryboardOptions sb_opts;
            sb_opts.cols = parsed.storyboard->first;
            sb_opts.rows = parsed.storyboard->second;
            sb_opts.scale = parsed.render_scale;
            sb_opts.scale_explicit = parsed.scale_explicit;
            sb_opts.debug = parsed.debug_overlays;
            auto res = render::render_animation_storyboard(session, project, parsed.eval_opts, dest,
                                                           sb_opts);
            emit_diagnostics(res.diagnostics(), err);
            if (!res.ok()) return 1;
            out << "rendered " << dest.string() << " (" << res.value() << " storyboard frames, "
                << sb_opts.cols << "x" << sb_opts.rows << ")\n";
            return 0;
        }

        // PNG frame sequence export (--frames-dir)
        if (!parsed.frames_dir.empty()) {
            render::AnimationExportOptions aopts;
            aopts.fps = parsed.fps.value_or(30.0);
            aopts.scale = parsed.render_scale;
            aopts.debug = parsed.debug_overlays;
            auto res = render::render_animation_to_frames(session, project, parsed.eval_opts,
                                                          parsed.frames_dir, aopts);
            emit_diagnostics(res.diagnostics(), err);
            if (!res.ok()) return 1;
            out << "rendered " << res.value() << " frame(s) -> " << parsed.frames_dir.string()
                << " (" << aopts.fps << " fps)\n";
            return 0;
        }

        // Animated GIF export (when --fps is given or -o ends in .gif)
        const bool is_gif_out =
            parsed.fps.has_value() || (!parsed.output_path.empty() &&
                                       parsed.output_path.extension() == ".gif");
        if (is_gif_out) {
            const fs::path dest =
                parsed.output_path.empty()
                    ? (renders_dir / (derive_output_stem(project.manifest, parsed.entry) + ".gif"))
                    : parsed.output_path;
            render::AnimationExportOptions aopts;
            aopts.fps = parsed.fps.value_or(30.0);
            aopts.scale = parsed.render_scale;
            aopts.debug = parsed.debug_overlays;
            auto res = render::render_animation_to_gif(session, project, parsed.eval_opts, dest,
                                                       aopts);
            emit_diagnostics(res.diagnostics(), err);
            if (!res.ok()) return 1;
            out << "rendered " << dest.string() << " (" << res.value() << " frames @ " << aopts.fps
                << " fps)\n";
            return 0;
        }

        if (parsed.render_all) {
            if (project.manifest.entries.empty()) {
                err << "error[E400]: no 'entries' declared in project.toon for --all\n";
                return 1;
            }
            for (const auto& entry : project.manifest.entries) {
                const fs::path dest = renders_dir / (entry.key + ".png");
                const int rc =
                    render_single_entry(project, session, parsed, entry.key, dest, out, err);
                if (rc != 0) return rc;
            }
            return 0;
        }

        const fs::path dest =
            parsed.output_path.empty()
                ? (renders_dir / (derive_output_stem(project.manifest, parsed.entry) + ".png"))
                : parsed.output_path;
        return render_single_entry(project, session, parsed, parsed.entry, dest, out, err);
    }

    if (cmd == "check" && parsed.check_all) {
        std::vector<std::string> targets;
        std::unordered_set<std::string> covered_graphics;

        for (const auto& entry : project.manifest.entries) {
            targets.push_back(entry.key);
            if (entry.value.starts_with("@art/")) {
                covered_graphics.insert(entry.value.substr(5));
            } else {
                covered_graphics.insert(entry.value);
            }
        }
        for (const auto& g : project.graphics) {
            if (g.kind == ir::GraphicKind::Scene &&
                covered_graphics.count(g.canonical_id) == 0) {
                targets.push_back(g.canonical_id);
            }
        }

        bool any_error = false;
        size_t checked_scenes = 0;
        for (const auto& target : targets) {
            eval::EvalOptions eopts = parsed.eval_opts;
            eopts.entry = target;
            eopts.text_measurer = &session.text_measurer();
            eopts.image_prober = &session.image_prober();
            auto ev = eval::evaluate_project(project, eopts);
            emit_diagnostics(ev.diagnostics(), err);
            if (!ev.ok()) {
                any_error = true;
                continue;
            }
            ++checked_scenes;
            if (parsed.check_bounds) {
                Diagnostics bdiags;
                inspect::check_project_bounds(project, eopts, ev.value(), bdiags,
                                              parsed.eval_opts.strict);
                emit_diagnostics(bdiags, err);
                if (bdiags.has_errors()) any_error = true;
            } else {
                Diagnostics gdiags;
                inspect::check_scene_glyphs(ev.value(), gdiags, parsed.eval_opts.strict);
                emit_diagnostics(gdiags, err);
                if (gdiags.has_errors()) any_error = true;
            }
        }
        if (any_error) return 1;
        out << "ok: " << project.manifest.name << " (" << checked_scenes << " scene(s), "
            << project.graphics.size() << " graphic(s) checked)\n";
        return 0;
    }

    eval::EvalOptions eval_opts = parsed.eval_opts;
    eval_opts.text_measurer = &session.text_measurer();
    eval_opts.image_prober = &session.image_prober();

    auto evaluated = eval::evaluate_project(project, eval_opts);
    emit_diagnostics(evaluated.diagnostics(), err);
    if (!evaluated.ok()) {
        return 1;
    }

    const auto& scene = evaluated.value();

    if (cmd == "check") {
        if (parsed.check_bounds) {
            Diagnostics bdiags;
            inspect::check_project_bounds(project, eval_opts, scene, bdiags,
                                          parsed.eval_opts.strict);
            emit_diagnostics(bdiags, err);
            if (bdiags.has_errors()) return 1;
        } else {
            Diagnostics gdiags;
            inspect::check_scene_glyphs(scene, gdiags, parsed.eval_opts.strict);
            emit_diagnostics(gdiags, err);
            if (gdiags.has_errors()) return 1;
        }
        const long w = std::lround(scene.artboard_w);
        const long h = std::lround(scene.artboard_h);
        out << "ok: " << project.manifest.name << " (" << w << "x" << h << "px @ " << scene.dpi
            << "dpi)\n";
        return 0;
    }

    if (cmd == "inspect") {
        inspect::InspectOptions iopts;
        iopts.format = parsed.inspect_format;
        iopts.include_anchors = parsed.include_anchors;
        iopts.include_details = parsed.include_details;
        iopts.max_depth = parsed.inspect_max_depth;
        iopts.filter = parsed.inspect_filter;
        iopts.summary = parsed.inspect_summary;
        out << inspect::inspect_scene(scene, iopts);
        if (parsed.check_bounds) {
            Diagnostics bdiags;
            inspect::check_project_bounds(project, eval_opts, scene, bdiags,
                                          parsed.eval_opts.strict);
            emit_diagnostics(bdiags, err);
            if (bdiags.has_errors()) return 1;
        }
        return 0;
    }

    if (cmd == "bake") {
        bake::BakeOptions bopts;
        bopts.node_id = parsed.bake_node_id;
        bopts.bake_strokes = parsed.bake_strokes;
        bopts.flat = parsed.bake_flat;
        bopts.keep_refs = parsed.bake_keep_refs;
        bopts.parts_dir_name = parsed.output_path.stem().string();
        auto baked = bake::bake_scene(scene, bopts);
        emit_diagnostics(baked.diagnostics(), err);
        if (!baked.ok()) {
            return 1;
        }
        const fs::path base_dir = parsed.output_path.parent_path();
        for (const auto& ef : baked.value().extra_files) {
            const fs::path ef_path = base_dir.empty() ? fs::path(ef.rel_path) : (base_dir / ef.rel_path);
            if (!write_text_file_atomic(ef_path, ef.content)) {
                err << "error: failed to write baked component '" << ef_path.string() << "'\n";
                return 1;
            }
        }
        if (!write_text_file_atomic(parsed.output_path, baked.value().main_content)) {
            err << "error: failed to write baked file '" << parsed.output_path.string() << "'\n";
            return 1;
        }
        out << "baked " << parsed.output_path.string()
            << (parsed.bake_node_id.has_value() ? (" (component: " + *parsed.bake_node_id)
                                                : " (scene");
        if (!baked.value().extra_files.empty()) {
            const fs::path parts_rel =
                base_dir.empty() ? fs::path(bopts.parts_dir_name)
                                 : (base_dir / bopts.parts_dir_name);
            out << ", " << baked.value().extra_files.size() << " component(s) in "
                << parts_rel.string() << "/";
        }
        out << ")\n";
        return 0;
    }

    return 2;
}

int cmd_deps(const std::vector<std::string_view>& args, std::ostream& out, std::ostream& err) {
    if (args.empty()) {
        print_subcommand_help("deps", out);
        return 0;
    }

    std::string_view action;
    fs::path project_dir = ".";
    std::string alias_filter;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const size_t eq = a.find('=');
        const std::string_view opt = (eq == std::string_view::npos) ? a : a.substr(0, eq);

        if (a.starts_with("-") && !is_flag_allowed("deps", opt)) {
            err << "error: unknown option '" << a << "' for 'deps'\n";
            return 2;
        }

        if (opt == "-h" || opt == "--help") {
            print_subcommand_help("deps", out);
            return 0;
        }
        if (opt == "-p" || opt == "--project") {
            if (eq != std::string_view::npos) {
                project_dir = fs::path(a.substr(eq + 1));
            } else if (i + 1 < args.size()) {
                project_dir = fs::path(args[++i]);
            } else {
                err << "error: missing value for option '" << a << "'\n";
                return 2;
            }
        } else if (action.empty()) {
            action = a;
        } else if (action == "update" && alias_filter.empty()) {
            alias_filter = std::string(a);
        } else {
            err << "error: unexpected argument '" << a << "' for 'deps'\n";
            return 2;
        }
    }

    if (action != "sync" && action != "update") {
        err << "error: unknown 'deps' action '" << action << "' (expected 'sync' or 'update')\n";
        return 2;
    }

    pkg::PackageOptions opts;
    auto res = (action == "sync") ? pkg::sync_dependencies(project_dir, opts)
                                  : pkg::update_dependencies(project_dir, alias_filter, opts);
    emit_diagnostics(res.diagnostics(), err);
    if (!res.ok()) {
        return 1;
    }

    const auto& lock = res.value();
    out << (action == "sync" ? "synced " : "updated ") << lock.packages.size()
        << " remote package(s) -> " << (project_dir / "codlustrator.lock").string() << "\n";
    for (const auto& p : lock.packages) {
        out << "  " << p.alias << " @ " << p.ref << " (" << p.commit.substr(0, 12) << ")\n";
    }
    return 0;
}

std::string json_escape_str(std::string_view sv) {
    std::string out;
    out.reserve(sv.size() + 2);
    out.push_back('"');
    for (char c : sv) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    out.push_back('"');
    return out;
}

int cmd_brushes(const std::vector<std::string_view>& args, std::ostream& out, std::ostream& err) {
    std::vector<std::string> filter_tags;
    std::optional<ir::BrushMedium> filter_medium;
    fs::path project_dir = ".";
    bool project_explicit = false;
    bool json_format = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const size_t eq = a.find('=');
        const std::string_view opt = (eq == std::string_view::npos) ? a : a.substr(0, eq);

        if (a.starts_with("-") && !is_flag_allowed("brushes", opt)) {
            err << "error: unknown option '" << a << "' for 'brushes'\n";
            return 2;
        }
        if (opt == "-h" || opt == "--help") {
            print_subcommand_help("brushes", out);
            return 0;
        }
        auto read_val = [&](std::string_view& val) -> bool {
            if (eq != std::string_view::npos) {
                val = a.substr(eq + 1);
                return true;
            }
            if (i + 1 >= args.size()) {
                err << "error: missing value for option '" << a << "'\n";
                return false;
            }
            val = args[++i];
            return true;
        };
        if (opt == "--tag") {
            std::string_view val;
            if (!read_val(val)) return 2;
            filter_tags.emplace_back(val);
        } else if (opt == "--medium") {
            std::string_view val;
            if (!read_val(val)) return 2;
            auto med = ir::parse_brush_medium(val);
            if (!med.has_value()) {
                err << "error: unknown brush medium '" << val
                    << "' (expected ink, pen, marker, pencil, charcoal, paint, pastel, or "
                       "geometric)\n";
                return 2;
            }
            filter_medium = *med;
        } else if (opt == "-p" || opt == "--project") {
            std::string_view val;
            if (!read_val(val)) return 2;
            project_dir = fs::path(val);
            project_explicit = true;
        } else if (opt == "--format") {
            std::string_view val;
            if (!read_val(val)) return 2;
            if (val == "toon") json_format = false;
            else if (val == "json") json_format = true;
            else {
                err << "error: invalid --format '" << val << "' (expected 'toon' or 'json')\n";
                return 2;
            }
        } else {
            err << "error: unexpected argument '" << a << "' for 'brushes'\n";
            return 2;
        }
    }

    struct BrushRow {
        std::string ref;
        std::string kind;
        std::string type;
        std::string medium;
        size_t variants = 1;
        std::string rec_width;
        std::vector<std::string> tags;
    };

    auto fmt_num_compact = [](double v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f", v);
        std::string s(buf);
        if (s.find('.') != std::string::npos) {
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
        }
        return s;
    };

    auto matches = [&](const std::optional<ir::BrushMedium>& med,
                       const std::vector<std::string>& tags) -> bool {
        if (filter_medium.has_value()) {
            if (!med.has_value() || *med != *filter_medium) return false;
        }
        for (const auto& ft : filter_tags) {
            if (std::find(tags.begin(), tags.end(), ft) == tags.end()) return false;
        }
        return true;
    };

    auto fmt_rw = [&](const std::optional<std::pair<double, double>>& rw) {
        if (!rw.has_value()) return std::string("—");
        return fmt_num_compact(rw->first) + "-" + fmt_num_compact(rw->second) + "px";
    };

    std::vector<BrushRow> rows;
    for (const auto& b : ir::std_brushes()) {
        if (!matches(b.medium, b.tags)) continue;
        rows.push_back(BrushRow{
            "@std/brushes/" + b.id,
            "brush",
            std::string(ir::brush_type_name(b.type)),
            std::string(ir::brush_medium_name(b.medium)),
            std::max<size_t>(1, b.variants.size()),
            fmt_rw(b.recommended_width),
            b.tags,
        });
    }

    std::vector<std::string> all_tags;
    {
        const auto canon_tags = ir::all_brush_tags();
        all_tags.reserve(canon_tags.size());
        for (const auto& t : canon_tags) all_tags.emplace_back(t);
    }
    auto add_header_tag = [&](const std::string& t) {
        if (!t.empty() && std::find(all_tags.begin(), all_tags.end(), t) == all_tags.end()) {
            all_tags.push_back(t);
        }
    };
    auto merge_tags = [&](const std::vector<std::string>& base,
                          const std::vector<std::string>& custom) {
        std::vector<std::string> out_tags;
        out_tags.reserve(base.size() + custom.size());
        for (const auto& t : base) {
            if (!t.empty() && std::find(out_tags.begin(), out_tags.end(), t) == out_tags.end()) {
                out_tags.push_back(t);
            }
            add_header_tag(t);
        }
        for (const auto& t : custom) {
            if (!t.empty() && std::find(out_tags.begin(), out_tags.end(), t) == out_tags.end()) {
                out_tags.push_back(t);
            }
            add_header_tag(t);
        }
        return out_tags;
    };

    auto append_project_brushes = [&](const ir::ProjectIR& proj, const std::string& alias) {
        const std::string prefix = alias.empty() ? "@brushes/" : ("@" + alias + "/brushes/");
        for (const auto& b : proj.brushes) {
            auto combined = merge_tags(b.tags, b.custom_tags);
            if (!matches(b.medium, combined)) continue;
            rows.push_back(BrushRow{
                prefix + b.id,
                "brush",
                std::string(ir::brush_type_name(b.type)),
                std::string(ir::brush_medium_name(b.medium)),
                std::max<size_t>(1, b.variants.size()),
                fmt_rw(b.recommended_width),
                std::move(combined),
            });
        }
        for (const auto& g : proj.brush_groups) {
            auto combined = merge_tags(g.tags, g.custom_tags);
            if (!matches(g.medium, combined)) continue;
            rows.push_back(BrushRow{
                prefix + g.id,
                "brush_group",
                "group",
                g.medium ? std::string(ir::brush_medium_name(*g.medium)) : "mixed",
                g.brushes.size(),
                fmt_rw(g.recommended_width),
                std::move(combined),
            });
        }
    };

    std::error_code ec;
    const bool has_manifest = fs::exists(project_dir / "project.toon", ec);
    if (project_explicit || has_manifest) {
        auto loaded = loader::load_project(project_dir);
        emit_diagnostics(loaded.diagnostics(), err);
        if (!loaded.ok()) {
            return 1;
        }
        const auto& root_proj = loaded.value();
        append_project_brushes(root_proj, "");

        pkg::Lockfile lockfile;
        auto lock_res = pkg::load_lockfile(root_proj.root_dir / "codlustrator.lock");
        if (lock_res.ok()) lockfile = lock_res.take_value();
        pkg::PackageOptions popts;
        popts.offline = true;
        for (const auto& dep : root_proj.manifest.deps) {
            auto ddir = pkg::resolve_dependency_dir(root_proj.root_dir, dep.key, dep.value,
                                                    lockfile, popts, dep.span);
            if (!ddir.ok()) continue;
            auto dproj = loader::load_project(ddir.value());
            if (!dproj.ok()) continue;
            append_project_brushes(dproj.value(), dep.key);
        }
    }

    auto join_tags = [](const std::vector<std::string>& ts) {
        std::string s;
        for (size_t i = 0; i < ts.size(); ++i) {
            if (i > 0) s += ' ';
            s += ts[i];
        }
        return s;
    };

    if (json_format) {
        out << "{\n  \"mediums\": [";
        const auto meds = ir::all_brush_mediums();
        for (size_t i = 0; i < meds.size(); ++i) {
            if (i > 0) out << ", ";
            out << json_escape_str(meds[i]);
        }
        out << "],\n  \"tags\": [";
        for (size_t i = 0; i < all_tags.size(); ++i) {
            if (i > 0) out << ", ";
            out << json_escape_str(all_tags[i]);
        }
        out << "],\n  \"brushes\": [\n";
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            out << "    {\"ref\": " << json_escape_str(r.ref)
                << ", \"kind\": " << json_escape_str(r.kind)
                << ", \"type\": " << json_escape_str(r.type)
                << ", \"medium\": " << json_escape_str(r.medium)
                << ", \"variants\": " << r.variants
                << ", \"recommended_width\": " << json_escape_str(r.rec_width)
                << ", \"tags\": [";
            for (size_t ti = 0; ti < r.tags.size(); ++ti) {
                if (ti > 0) out << ", ";
                out << json_escape_str(r.tags[ti]);
            }
            out << "]}" << (i + 1 < rows.size() ? "," : "") << "\n";
        }
        out << "  ]\n}\n";
        return 0;
    }

    out << "mediums: [";
    const auto meds = ir::all_brush_mediums();
    for (size_t i = 0; i < meds.size(); ++i) {
        if (i > 0) out << ", ";
        out << meds[i];
    }
    out << "]\ntags: [";
    for (size_t i = 0; i < all_tags.size(); ++i) {
        if (i > 0) out << ", ";
        out << all_tags[i];
    }
    out << "]\nbrushes[" << rows.size() << "]{ref,kind,type,medium,variants,recommended_width,tags}:\n";
    for (const auto& r : rows) {
        out << "  " << r.ref << "," << r.kind << "," << r.type << "," << r.medium << ","
            << r.variants << "," << r.rec_width << ",\"" << join_tags(r.tags) << "\"\n";
    }
    return 0;
}

int cmd_info(const std::vector<std::string_view>& args, std::ostream& out, std::ostream& err) {
    fs::path project_dir = ".";
    inspect::InfoOptions opts;
    bool has_entry = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const size_t eq = a.find('=');
        const std::string_view opt = (eq == std::string_view::npos) ? a : a.substr(0, eq);

        if (a.starts_with("-") && !is_flag_allowed("info", opt)) {
            err << "error: unknown option '" << a << "' for 'info'\n";
            return 2;
        }
        if (opt == "-h" || opt == "--help") {
            print_subcommand_help("info", out);
            return 0;
        }
        auto read_val = [&](std::string_view& val) -> bool {
            if (eq != std::string_view::npos) {
                val = a.substr(eq + 1);
                return true;
            }
            if (i + 1 >= args.size()) {
                err << "error: missing value for option '" << a << "'\n";
                return false;
            }
            val = args[++i];
            return true;
        };
        if (opt == "-p" || opt == "--project") {
            std::string_view val;
            if (!read_val(val)) return 2;
            project_dir = fs::path(val);
        } else if (opt == "--palette") {
            std::string_view val;
            if (!read_val(val)) return 2;
            opts.palette_override = std::string(val);
        } else if (opt == "--format") {
            std::string_view val;
            if (!read_val(val)) return 2;
            if (val == "toon") {
                opts.format = inspect::InspectFormat::Toon;
            } else if (val == "json") {
                opts.format = inspect::InspectFormat::Json;
            } else {
                err << "error: unknown --format '" << val << "' (expected 'toon' or 'json')\n";
                return 2;
            }
        } else if (!has_entry) {
            opts.entry = std::string(a);
            has_entry = true;
        } else {
            err << "error: unexpected positional argument '" << a << "' for 'info'\n";
            return 2;
        }
    }

    auto loaded = loader::load_project(project_dir);
    emit_diagnostics(loaded.diagnostics(), err);
    if (!loaded.ok()) {
        return 1;
    }

    auto info = inspect::inspect_project_info(loaded.value(), opts);
    emit_diagnostics(info.diagnostics(), err);
    if (!info.ok()) {
        return 1;
    }

    out << info.value();
    return 0;
}

void collect_toon_files_recursive(const fs::path& dir, std::vector<fs::path>& out_files) {
    std::error_code ec;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        std::error_code st_ec;
        if (entry.is_directory(st_ec) && !st_ec) {
            const std::string fname = entry.path().filename().string();
            if (fname.starts_with('.')) {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (entry.is_regular_file(st_ec) && !st_ec && entry.path().extension() == ".toon") {
            out_files.push_back(entry.path());
        }
    }
}

int cmd_fmt(const std::vector<std::string_view>& args, std::ostream& out, std::ostream& err) {
    fs::path project_dir = ".";
    bool check_only = false;
    bool fix_counts = false;
    std::vector<fs::path> explicit_paths;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const size_t eq = a.find('=');
        const std::string_view opt = (eq == std::string_view::npos) ? a : a.substr(0, eq);

        if (a.starts_with("-") && !is_flag_allowed("fmt", opt)) {
            err << "error: unknown option '" << a << "' for 'fmt'\n";
            return 2;
        }
        if (opt == "-h" || opt == "--help") {
            print_subcommand_help("fmt", out);
            return 0;
        }
        if (opt == "--check") {
            check_only = true;
        } else if (opt == "--fix-counts") {
            fix_counts = true;
        } else if (opt == "-p" || opt == "--project") {
            std::string_view val;
            if (eq != std::string_view::npos) {
                val = a.substr(eq + 1);
            } else if (i + 1 < args.size()) {
                val = args[++i];
            } else {
                err << "error: missing value for option '" << a << "'\n";
                return 2;
            }
            project_dir = fs::path(val);
        } else {
            explicit_paths.emplace_back(a);
        }
    }

    std::vector<fs::path> targets;
    std::error_code ec;
    if (!explicit_paths.empty()) {
        for (const auto& p : explicit_paths) {
            if (!fs::exists(p, ec) || ec) {
                err << "error: path not found '" << p.string() << "'\n";
                return 1;
            }
            if (fs::is_directory(p, ec)) {
                collect_toon_files_recursive(p, targets);
            } else {
                targets.push_back(p);
            }
        }
    } else {
        if (!fs::exists(project_dir, ec) || ec || !fs::is_directory(project_dir, ec)) {
            err << "error: project directory not found '" << project_dir.string() << "'\n";
            return 1;
        }
        collect_toon_files_recursive(project_dir, targets);
    }

    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());

    toon::FormatOptions fopts;
    fopts.fix_counts = fix_counts;
    bool any_changed = false;
    bool had_error = false;

    for (const auto& path : targets) {
        std::string content;
        {
            std::ifstream f(path, std::ios::in | std::ios::binary);
            if (!f.is_open()) {
                err << "error[E100]: failed to open file '" << path.string() << "'\n";
                had_error = true;
                continue;
            }
            std::ostringstream ss;
            ss << f.rdbuf();
            if (f.bad()) {
                err << "error[E100]: failed to read file '" << path.string() << "'\n";
                had_error = true;
                continue;
            }
            content = ss.str();
        } // handle closed immediately (non-locking contract)

        auto res = toon::format_string(content, path.string(), fopts);
        emit_diagnostics(res.diagnostics(), err);
        if (!res.ok()) {
            had_error = true;
            continue;
        }

        const auto& fr = res.value();
        if (!fr.changed) continue;
        any_changed = true;

        if (check_only) {
            out << "would reformat " << path.string();
            if (fr.fixed_count_headers > 0) {
                out << " (fix " << fr.fixed_count_headers << " count(s))";
            }
            out << "\n";
        } else {
            if (!write_text_file_atomic(path, fr.formatted)) {
                err << "error: failed to write formatted file '" << path.string() << "'\n";
                had_error = true;
                continue;
            }
            out << "formatted " << path.string();
            if (fr.fixed_count_headers > 0) {
                out << " (fixed " << fr.fixed_count_headers << " count(s))";
            }
            out << "\n";
        }
    }

    if (had_error || (check_only && any_changed)) {
        return 1;
    }
    return 0;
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
                out << "codlustrator " << version_string() << "\n";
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

    if (subcmd == "info") {
        return cmd_info(rest, out, err);
    }

    if (subcmd == "fmt") {
        return cmd_fmt(rest, out, err);
    }

    if (subcmd == "deps") {
        return cmd_deps(rest, out, err);
    }

    if (subcmd == "brushes") {
        return cmd_brushes(rest, out, err);
    }

    if (subcmd == "guide") {
        for (const auto a : rest) {
            if (a == "-h" || a == "--help") {
                print_subcommand_help("guide", out);
                return 0;
            }
            err << "error: unknown option '" << a << "' for 'guide'\n";
            return 2;
        }
        out << embedded::cli_guide();
        return 0;
    }

    if (subcmd == "schema") {
        std::string_view topic;
        for (const auto a : rest) {
            if (a == "-h" || a == "--help") {
                print_subcommand_help("schema", out);
                return 0;
            }
            if (a.starts_with("-")) {
                err << "error: unknown option '" << a << "' for 'schema'\n";
                return 2;
            }
            if (topic.empty()) {
                topic = a;
            } else {
                err << "error: unexpected argument '" << a << "' for 'schema'\n";
                return 2;
            }
        }
        if (topic.empty()) {
            out << schema::format_schema_overview();
            return 0;
        }
        if (topic == "cli") {
            out << format_cli_schema();
            return 0;
        }
        if (topic == "markdown-schema") {
            out << schema::format_schema_markdown_reference();
            return 0;
        }
        if (topic == "markdown-animatable") {
            out << schema::format_animatable_markdown_reference();
            return 0;
        }
        if (topic == "markdown-cli") {
            out << format_cli_markdown_reference();
            return 0;
        }
        if (topic == "markdown-subschemas") {
            out << schema::format_subschema_markdown_reference();
            return 0;
        }
        if (auto formatted = schema::format_schema_topic(topic)) {
            out << *formatted;
            return 0;
        }
        std::string suggestion = schema::suggest_schema_topic(topic);
        err << "error: unknown schema topic '" << topic << "'";
        if (!suggestion.empty()) {
            err << " (did you mean '" << suggestion << "'?)";
        }
        err << " (run 'codlustrator schema' to list valid topics)\n";
        return 2;
    }

    if (subcmd == "check" || subcmd == "render" || subcmd == "inspect" || subcmd == "bake") {
        CommonArgs parsed;
        const int parse_rc = parse_eval_args(subcmd, rest, parsed, err);
        if (parse_rc != 0) {
            return parse_rc;
        }
        if (parsed.show_help) {
            print_subcommand_help(subcmd, out);
            return 0;
        }
        return run_pipeline(subcmd, parsed, out, err);
    }

    err << "error: unknown command '" << subcmd << "'\n";
    print_usage(err);
    return 2;
}

} // namespace codlustrator::cli
