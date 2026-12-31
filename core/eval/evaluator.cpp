#include "eval/evaluator.h"

#include "eval/animation.h"
#include "expr/evaluator.h"
#include "fonts/font_resolver.h"
#include "ir/schema_registry.h"
#include "loader/project_loader.h"
#include "pkg/import_resolver.h"
#include "pkg/lockfile.h"
#include "pkg/package_manager.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codlustrator::eval {

namespace fs = std::filesystem;

namespace {

constexpr int kMaxRecursionDepth = 32;

std::optional<Vec2> builtin_anchor(const WorldBounds& b, std::string_view name) noexcept {
    if (name == "origin") return Vec2{0.0, 0.0};
    if (name == "top-left") return Vec2{b.x, b.y};
    if (name == "top-center") return Vec2{b.x + b.w * 0.5, b.y};
    if (name == "top-right") return Vec2{b.x + b.w, b.y};
    if (name == "center-left") return Vec2{b.x, b.y + b.h * 0.5};
    if (name == "center") return Vec2{b.x + b.w * 0.5, b.y + b.h * 0.5};
    if (name == "center-right") return Vec2{b.x + b.w, b.y + b.h * 0.5};
    if (name == "bottom-left") return Vec2{b.x, b.y + b.h};
    if (name == "bottom-center") return Vec2{b.x + b.w * 0.5, b.y + b.h};
    if (name == "bottom-right") return Vec2{b.x + b.w, b.y + b.h};
    return std::nullopt;
}

std::optional<Vec2> find_node_local_anchor(const EvaluatedNode& node,
                                           std::string_view name) noexcept {
    for (const auto& a : node.anchors) {
        if (a.name == name) return a.local_pos;
    }
    return builtin_anchor(node.local_bounds, name);
}

// Parses compact SVG path `d` strings into normalized M/L/C/Z commands.
std::vector<EvaluatedPathCommand> parse_svg_path_d(std::string_view d) {
    std::vector<EvaluatedPathCommand> out;
    size_t i = 0;

    auto skip_ws = [&]() {
        while (i < d.size() && (d[i] == ' ' || d[i] == '\t' || d[i] == '\n' || d[i] == '\r' ||
                                d[i] == ',')) {
            ++i;
        }
    };

    auto has_number = [&]() -> bool {
        skip_ws();
        if (i >= d.size()) return false;
        const char c = d[i];
        return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.';
    };

    auto read_number = [&]() -> double {
        skip_ws();
        size_t start = i;
        if (i < d.size() && (d[i] == '+' || d[i] == '-')) ++i;
        while (i < d.size() && d[i] >= '0' && d[i] <= '9') ++i;
        if (i < d.size() && d[i] == '.') {
            ++i;
            while (i < d.size() && d[i] >= '0' && d[i] <= '9') ++i;
        }
        if (i < d.size() && (d[i] == 'e' || d[i] == 'E')) {
            ++i;
            if (i < d.size() && (d[i] == '+' || d[i] == '-')) ++i;
            while (i < d.size() && d[i] >= '0' && d[i] <= '9') ++i;
        }
        std::string tmp(d.substr(start, i - start));
        return std::strtod(tmp.c_str(), nullptr);
    };

    double cur_x = 0.0, cur_y = 0.0;
    double start_x = 0.0, start_y = 0.0;
    double last_cp_x = 0.0, last_cp_y = 0.0;
    char last_cmd = 0;
    char cmd = 0;

    while (i < d.size()) {
        skip_ws();
        if (i >= d.size()) break;
        if ((d[i] >= 'A' && d[i] <= 'Z') || (d[i] >= 'a' && d[i] <= 'z')) {
            cmd = d[i++];
        } else if (cmd == 0) {
            break;
        }

        if (cmd == 'Z' || cmd == 'z') {
            out.push_back(EvaluatedPathCommand{'Z', 0, 0, 0, 0, start_x, start_y});
            cur_x = start_x;
            cur_y = start_y;
            last_cmd = cmd;
            cmd = 0;
            continue;
        }

        bool rel = (cmd >= 'a' && cmd <= 'z');
        char up = rel ? static_cast<char>(cmd - 'a' + 'A') : cmd;

        if (up == 'M') {
            double x = read_number();
            double y = read_number();
            if (rel) {
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'M', 0, 0, 0, 0, x, y});
            cur_x = start_x = x;
            cur_y = start_y = y;
            last_cmd = cmd;
            cmd = rel ? 'l' : 'L';
        } else if (up == 'L') {
            double x = read_number();
            double y = read_number();
            if (rel) {
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, x, y});
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'H') {
            double x = read_number();
            if (rel) x += cur_x;
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, x, cur_y});
            cur_x = x;
            last_cmd = cmd;
        } else if (up == 'V') {
            double y = read_number();
            if (rel) y += cur_y;
            out.push_back(EvaluatedPathCommand{'L', 0, 0, 0, 0, cur_x, y});
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'C') {
            double x1 = read_number(), y1 = read_number();
            double x2 = read_number(), y2 = read_number();
            double x = read_number(), y = read_number();
            if (rel) {
                x1 += cur_x;
                y1 += cur_y;
                x2 += cur_x;
                y2 += cur_y;
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'C', x1, y1, x2, y2, x, y});
            last_cp_x = x2;
            last_cp_y = y2;
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'S') {
            double x1 = cur_x, y1 = cur_y;
            if (last_cmd == 'C' || last_cmd == 'c' || last_cmd == 'S' || last_cmd == 's') {
                x1 = 2.0 * cur_x - last_cp_x;
                y1 = 2.0 * cur_y - last_cp_y;
            }
            double x2 = read_number(), y2 = read_number();
            double x = read_number(), y = read_number();
            if (rel) {
                x2 += cur_x;
                y2 += cur_y;
                x += cur_x;
                y += cur_y;
            }
            out.push_back(EvaluatedPathCommand{'C', x1, y1, x2, y2, x, y});
            last_cp_x = x2;
            last_cp_y = y2;
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else if (up == 'Q') {
            double qx = read_number(), qy = read_number();
            double x = read_number(), y = read_number();
            if (rel) {
                qx += cur_x;
                qy += cur_y;
                x += cur_x;
                y += cur_y;
            }
            const double c1x = cur_x + (2.0 / 3.0) * (qx - cur_x);
            const double c1y = cur_y + (2.0 / 3.0) * (qy - cur_y);
            const double c2x = x + (2.0 / 3.0) * (qx - x);
            const double c2y = y + (2.0 / 3.0) * (qy - y);
            out.push_back(EvaluatedPathCommand{'C', c1x, c1y, c2x, c2y, x, y});
            last_cp_x = qx;
            last_cp_y = qy;
            cur_x = x;
            cur_y = y;
            last_cmd = cmd;
        } else {
            // Skip unsupported commands cleanly.
            while (has_number()) (void)read_number();
            last_cmd = cmd;
        }
    }
    return out;
}

WorldBounds compute_path_bounds(const std::vector<EvaluatedPathCommand>& cmds) noexcept {
    bool any = false;
    double min_x = 0.0, max_x = 0.0, min_y = 0.0, max_y = 0.0;
    auto add_pt = [&](double x, double y) {
        if (!any) {
            min_x = max_x = x;
            min_y = max_y = y;
            any = true;
        } else {
            min_x = std::min(min_x, x);
            max_x = std::max(max_x, x);
            min_y = std::min(min_y, y);
            max_y = std::max(max_y, y);
        }
    };
    for (const auto& c : cmds) {
        if (c.op == 'Z') continue;
        add_pt(c.x, c.y);
        if (c.op == 'C') {
            add_pt(c.x1, c.y1);
            add_pt(c.x2, c.y2);
        }
    }
    return any ? WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y} : WorldBounds{};
}

void propagate_world_transforms(EvaluatedNode& node, const Matrix3x3& parent_world) {
    node.world_transform = Matrix3x3::multiply(parent_world, node.local_transform);
    node.world_bounds = node.world_transform.transform_bounds(node.local_bounds);
    for (auto& a : node.anchors) {
        a.world_pos = node.world_transform.transform_point(a.local_pos);
    }
    if (auto* g = std::get_if<EvaluatedGroup>(&node.payload)) {
        for (auto& child : g->children) {
            propagate_world_transforms(child, node.world_transform);
        }
    }
    if (node.clip_node) {
        propagate_world_transforms(*node.clip_node, node.world_transform);
    }
    if (node.mask && node.mask->node) {
        propagate_world_transforms(*node.mask->node, node.world_transform);
    }
}

struct ScopeFrame {
    const ir::ProjectIR* project = nullptr;
    std::string graphic_id;
    fs::path source_dir;
    double ref_w = 0.0;
    double ref_h = 0.0;
    const ir::PaletteIR* active_palette = nullptr;
    std::unordered_map<std::string, expr::ExprValue> params;
    std::unordered_map<std::string, const ir::SlotBindingIR*> slots;
    std::unordered_map<std::string, const ir::TrackIR*> tracks;
    double sampled_time_sec = 0.0;
};

struct PendingNode {
    EvaluatedNode node;
    double local_x = 0.0;
    double local_y = 0.0;
    double local_rotate = 0.0;
    double local_sx = 1.0;
    double local_sy = 1.0;
    std::optional<ir::AnchorLinkIR> anchor_link;
};

class SceneEvaluator {
public:
    SceneEvaluator(const ir::ProjectIR& root_project, const EvalOptions& options)
        : root_project_(root_project),
          options_(options),
          measurer_(options.text_measurer ? options.text_measurer : &fallback_measurer_),
          prober_(options.image_prober ? options.image_prober : &default_prober_) {}

    Result<EvaluatedScene> run() {
        // 1. Register root project, load codlustrator.lock, and load local/remote dependencies.
        projects_[""] = &root_project_;
        auto lock_res = pkg::load_lockfile(root_project_.root_dir / "codlustrator.lock");
        if (lock_res.ok()) {
            lockfile_ = lock_res.take_value();
        } else {
            diags_.append(lock_res.take_diagnostics());
        }
        load_deps(root_project_);

        const double dpi =
            options_.dpi_override.has_value() ? *options_.dpi_override : root_project_.manifest.defaults.dpi;
        dpi_ = dpi;

        // 2. Resolve entry graphic (supports short names from manifest.entries, @art/..., or canonical IDs).
        std::string entry_ref = options_.entry;
        if (entry_ref.empty()) {
            for (const auto& e : root_project_.manifest.entries) {
                if (e.key == "default") {
                    entry_ref = e.value;
                    break;
                }
            }
        } else if (!entry_ref.starts_with("@") && !entry_ref.starts_with(".")) {
            for (const auto& e : root_project_.manifest.entries) {
                if (e.key == entry_ref) {
                    entry_ref = e.value;
                    break;
                }
            }
        }
        if (entry_ref.empty()) {
            diags_.add_error("E400", "no entry scene specified and no 'entries.default' in manifest",
                             root_project_.manifest.span);
            return Result<EvaluatedScene>::err(std::move(diags_));
        }

        auto entry_graphic = resolve_graphic_ref(root_project_, "", entry_ref, root_project_.manifest.span);
        if (!entry_graphic.has_value()) {
            return Result<EvaluatedScene>::err(std::move(diags_));
        }

        // 3. Resolve active default palette.
        std::string palette_ref_str = options_.palette_override.has_value()
                                          ? *options_.palette_override
                                          : root_project_.manifest.defaults.palette;
        if (!palette_ref_str.empty()) {
            default_palette_ =
                resolve_palette_ref(root_project_, palette_ref_str, root_project_.manifest.span);
        }

        // 4. Evaluate entry graphic (including top-level `use:` template delegation).
        EvaluatedScene scene;
        scene.dpi = dpi_;
        scene.time_sec = options_.time_sec;
        if (default_palette_) {
            scene.active_palette_id = default_palette_->id;
        }

        const ir::ProjectIR* target_proj = entry_graphic->first;
        const ir::GraphicIR* target_g = entry_graphic->second;

        // Collect CLI param overrides.
        std::unordered_map<std::string, std::string> cli_params;
        for (const auto& [k, v] : options_.param_overrides) {
            cli_params[k] = v;
        }

        ScopeFrame root_scope;
        root_scope.project = target_proj;
        root_scope.graphic_id = target_g->canonical_id;
        root_scope.source_dir = fs::path(target_g->source_file).parent_path();
        root_scope.active_palette = default_palette_;

        const ir::GraphicIR* render_graphic = target_g;
        const ir::ProjectIR* render_project = target_proj;

        if (target_g->use_ref.has_value()) {
            // Scene delegates to a template (`use: ./templates/event-flyer.toon`).
            auto tpl_res =
                resolve_graphic_ref(*target_proj, target_g->canonical_id, *target_g->use_ref,
                                    target_g->use_span);
            if (!tpl_res.has_value()) {
                return Result<EvaluatedScene>::err(std::move(diags_));
            }
            render_project = tpl_res->first;
            render_graphic = tpl_res->second;

            ScopeFrame scene_scope = root_scope;
            if (!target_g->params.empty()) {
                bind_graphic_params(*target_g, {}, cli_params, scene_scope, scene_scope,
                                    *target_proj, target_g->span);
            }

            root_scope.project = render_project;
            root_scope.graphic_id = render_graphic->canonical_id;
            root_scope.source_dir = fs::path(render_graphic->source_file).parent_path();

            // Bind template params from `with:` (evaluated in caller scene_scope) + CLI overrides + defaults.
            bind_graphic_params(*render_graphic, target_g->with, cli_params, scene_scope,
                                root_scope, *target_proj, target_g->use_span);
            for (const auto& sb : target_g->slots) {
                root_scope.slots[sb.name] = &sb;
            }
            slot_owner_project_ = target_proj;
            slot_owner_graphic_id_ = target_g->canonical_id;
        } else {
            bind_graphic_params(*render_graphic, {}, cli_params, root_scope, root_scope,
                                *target_proj, target_g->span);
        }

        if (root_scope.active_palette) {
            scene.active_palette_id = root_scope.active_palette->id;
        }

        // Register timeline tracks (from template and/or concrete scene).
        std::vector<const ir::TrackIR*> active_tracks;
        auto apply_timeline = [&](const std::optional<ir::TimelineIR>& tl) {
            if (!tl.has_value()) return;
            scene.duration_sec = std::max(scene.duration_sec, tl->duration_sec);
            scene.loop = tl->loop;
            root_scope.sampled_time_sec =
                sample_timeline_time(options_.time_sec, tl->duration_sec, tl->loop);
            for (const auto& tr : tl->tracks) {
                root_scope.tracks[tr.target_node_id + "." + tr.property_name] = &tr;
                active_tracks.push_back(&tr);
            }
        };
        apply_timeline(render_graphic->timeline);
        if (target_g != render_graphic) {
            apply_timeline(target_g->timeline);
        }

        // 5. Evaluate root artboard (percent disallowed!).
        if (render_graphic->artboard.has_value()) {
            const auto& ab = *render_graphic->artboard;
            auto ab_ctx = make_expr_ctx(root_scope, expr::Axis::Horizontal, false);
            auto w_res = eval_length_prop(ab.width, ab_ctx);
            auto h_ctx = make_expr_ctx(root_scope, expr::Axis::Vertical, false);
            auto h_res = eval_length_prop(ab.height, h_ctx);
            if (w_res.has_value()) scene.artboard_w = *w_res;
            if (h_res.has_value()) scene.artboard_h = *h_res;

            artboard_w_ = scene.artboard_w;
            artboard_h_ = scene.artboard_h;
            root_scope.ref_w = scene.artboard_w;
            root_scope.ref_h = scene.artboard_h;

            if (ab.background.has_value()) {
                const WorldBounds ab_bounds{0.0, 0.0, scene.artboard_w, scene.artboard_h};
                if (auto bg = eval_paint(*ab.background, ab_bounds, root_scope, "", "")) {
                    scene.background = std::move(*bg);
                }
            }
        } else if (render_graphic->bounds.has_value()) {
            const auto& b = *render_graphic->bounds;
            auto w_res = eval_length_prop(b.width, make_expr_ctx(root_scope, expr::Axis::Horizontal, false));
            auto h_res = eval_length_prop(b.height, make_expr_ctx(root_scope, expr::Axis::Vertical, false));
            if (w_res.has_value()) scene.artboard_w = *w_res;
            if (h_res.has_value()) scene.artboard_h = *h_res;
            artboard_w_ = scene.artboard_w;
            artboard_h_ = scene.artboard_h;
            root_scope.ref_w = scene.artboard_w;
            root_scope.ref_h = scene.artboard_h;
        }

        // 6. Evaluate root nodes and solve anchors.
        scene.nodes = evaluate_node_list(render_graphic->nodes, root_scope, 0, true);
        for (auto& n : scene.nodes) {
            propagate_world_transforms(n, Matrix3x3::identity());
        }

        // 7. Validate all timeline track targets against evaluated scene nodes.
        for (const ir::TrackIR* tr : active_tracks) {
            const EvaluatedNode* target_node = scene.find_by_id(tr->target_node_id);
            if (!target_node) {
                diags_.add_error("E218",
                                 "timeline track references unknown node '" + tr->target_node_id +
                                     "'",
                                 tr->span);
                continue;
            }
            if (!ir::is_animatable_on_node(target_node->type_name, tr->property_name)) {
                diags_.add_error("E218",
                                 "property '" + tr->property_name + "' is not animatable on '" +
                                     target_node->type_name + "' node '" + tr->target_node_id + "'",
                                 tr->span);
                continue;
            }
            if (auto gprop = ir::parse_gradient_track_prop(tr->property_name)) {
                validate_gradient_track(*target_node, *tr, *gprop);
            } else if (auto eprop = ir::parse_effect_track_prop(tr->property_name)) {
                validate_effect_track(*target_node, *tr, *eprop);
            }
        }

        if (diags_.has_errors()) {
            return Result<EvaluatedScene>::err(std::move(diags_));
        }
        return Result<EvaluatedScene>::ok(std::move(scene), std::move(diags_));
    }

private:
    std::vector<std::string> dep_aliases(const ir::ProjectIR& proj) const {
        std::vector<std::string> out;
        out.reserve(proj.manifest.deps.size());
        for (const auto& d : proj.manifest.deps) {
            out.push_back(d.key);
        }
        return out;
    }

    void load_deps(const ir::ProjectIR& proj) {
        std::error_code ec;
        const std::string owner_key = fs::weakly_canonical(proj.root_dir, ec).string();
        loading_dirs_.insert(owner_key);

        pkg::PackageOptions pkg_opts;
        pkg_opts.offline = options_.offline;
        pkg_opts.cache_dir = options_.cache_dir_override;

        for (const auto& dep : proj.manifest.deps) {
            auto dir_res = pkg::resolve_dependency_dir(proj.root_dir, dep.key, dep.value, lockfile_,
                                                       pkg_opts, dep.span);
            if (!dir_res.ok()) {
                diags_.append(dir_res.take_diagnostics());
                continue;
            }
            const std::string dep_key = dir_res.value().string();
            if (loading_dirs_.count(dep_key) > 0) {
                diags_.add_error("E322", "circular package dependency involving '" + dep.key + "'",
                                 dep.span);
                continue;
            }
            if (auto it = owned_deps_.find(dep.key); it != owned_deps_.end()) {
                const std::string existing_dir =
                    fs::weakly_canonical(it->second->root_dir, ec).string();
                const std::string new_dir = fs::weakly_canonical(dir_res.value(), ec).string();
                if (existing_dir != new_dir) {
                    diags_.add_error(
                        "E325",
                        "conflicting package resolution for alias '" + dep.key + "'", dep.span);
                }
            } else {
                auto loaded = loader::load_project(dir_res.value());
                diags_.append(loaded.take_diagnostics());
                if (loaded.has_value()) {
                    auto ptr = std::make_unique<ir::ProjectIR>(loaded.take_value());
                    const ir::ProjectIR* raw = ptr.get();
                    owned_deps_[dep.key] = std::move(ptr);
                    projects_[dep.key] = raw;
                    load_deps(*raw);
                }
            }
        }
        loading_dirs_.erase(owner_key);
    }

    const ir::ProjectIR* find_project(std::string_view alias) const noexcept {
        auto it = projects_.find(std::string(alias));
        return it == projects_.end() ? nullptr : it->second;
    }

    const ir::PaletteIR* resolve_palette_ref(const ir::ProjectIR& current_proj,
                                             std::string_view ref_text, const SourceSpan& span) {
        if (ref_text == "@project.palette") {
            return default_palette_;
        }
        if (ref_text.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(ref_text, dep_aliases(current_proj), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return nullptr;
            }
            if (parsed.value().kind == pkg::RefKind::ProjectDefaultPalette) {
                return default_palette_;
            }
            const ir::ProjectIR* p =
                parsed.value().package_alias.empty() ? &current_proj
                                                     : find_project(parsed.value().package_alias);
            if (!p) {
                diags_.add_error("E320", "unknown package '" + parsed.value().package_alias + "'",
                                 span);
                return nullptr;
            }
            if (const auto* pal = p->find_palette(parsed.value().resource_id)) {
                return pal;
            }
            diags_.add_error("E320", "unknown palette '" + std::string(ref_text) + "'", span);
            return nullptr;
        }
        if (const auto* pal = current_proj.find_palette(ref_text)) {
            return pal;
        }
        diags_.add_error("E320", "unknown palette '" + std::string(ref_text) + "'", span);
        return nullptr;
    }

    std::optional<std::pair<const ir::ProjectIR*, const ir::GraphicIR*>> resolve_graphic_ref(
        const ir::ProjectIR& current_proj, std::string_view current_graphic_id,
        std::string_view ref_text, const SourceSpan& span) {
        if (ref_text.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(ref_text, dep_aliases(current_proj), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return std::nullopt;
            }
            const ir::ProjectIR* target_proj =
                parsed.value().package_alias.empty() ? &current_proj
                                                     : find_project(parsed.value().package_alias);
            if (!target_proj) {
                diags_.add_error("E320", "unknown package '" + parsed.value().package_alias + "'",
                                 span);
                return std::nullopt;
            }
            if (const auto* g = target_proj->find_graphic(parsed.value().resource_id)) {
                return std::make_pair(target_proj, g);
            }
            diags_.add_error("E400", "unknown graphic '" + std::string(ref_text) + "'", span);
            return std::nullopt;
        }

        if (ref_text.starts_with(".")) {
            auto rel = pkg::resolve_relative_graphic(current_graphic_id, ref_text, span);
            if (!rel.ok()) {
                diags_.append(rel.take_diagnostics());
                return std::nullopt;
            }
            if (const auto* g = current_proj.find_graphic(rel.value())) {
                return std::make_pair(&current_proj, g);
            }
            diags_.add_error("E400",
                             "unknown graphic '" + rel.value() + "' (from '" +
                                 std::string(ref_text) + "')",
                             span);
            return std::nullopt;
        }

        if (const auto* g = current_proj.find_graphic(ref_text)) {
            return std::make_pair(&current_proj, g);
        }
        diags_.add_error("E400", "unknown graphic '" + std::string(ref_text) + "'", span);
        return std::nullopt;
    }

    std::optional<expr::ColorValue> lookup_palette_color(const ir::PaletteIR* pal,
                                                         std::string_view color_id,
                                                         const ScopeFrame& scope) {
        if (!pal) return std::nullopt;
        for (const auto& c : pal->colors) {
            if (c.id == color_id) {
                if (c.value.is_literal()) {
                    return expr::parse_hex_color(*c.value.as_literal());
                }
                auto ctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
                auto res = expr::eval_color(c.value.as_expr()->text, c.span, ctx);
                if (res.ok()) return res.value();
                diags_.append(res.take_diagnostics());
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    expr::ExprContext make_expr_ctx(const ScopeFrame& scope, expr::Axis axis,
                                    bool allow_percent) {
        expr::ExprContext ctx;
        ctx.dpi = dpi_;
        ctx.ref_w = scope.ref_w;
        ctx.ref_h = scope.ref_h;
        ctx.artboard_w = artboard_w_;
        ctx.artboard_h = artboard_h_;
        ctx.axis = axis;
        ctx.allow_percent = allow_percent;

        ctx.lookup_var = [this, &scope](std::string_view name) -> std::optional<expr::ExprValue> {
            // Check dotted palette access: $palette.primary
            if (const size_t dot = name.find('.'); dot != std::string_view::npos) {
                std::string_view base = name.substr(0, dot);
                std::string_view member = name.substr(dot + 1);
                if (base == "palette") {
                    if (auto col = lookup_palette_color(scope.active_palette, member, scope)) {
                        return expr::ExprValue::color(*col);
                    }
                }
                auto it = scope.params.find(std::string(base));
                if (it != scope.params.end() && it->second.is_palette_ref()) {
                    const ir::PaletteIR* pal =
                        resolve_palette_ref(*scope.project, it->second.as_palette_ref().ref, {});
                    if (auto col = lookup_palette_color(pal, member, scope)) {
                        return expr::ExprValue::color(*col);
                    }
                }
            }
            auto it = scope.params.find(std::string(name));
            if (it != scope.params.end()) {
                return it->second;
            }
            return std::nullopt;
        };

        ctx.lookup_ref = [this, &scope](std::string_view ref) -> std::optional<expr::ExprValue> {
            if (ref == "@project.palette") {
                return expr::ExprValue::palette_ref("@project.palette");
            }
            auto parsed = pkg::parse_at_ref(ref, dep_aliases(*scope.project), {});
            if (!parsed.ok()) return std::nullopt;
            if (parsed.value().kind == pkg::RefKind::Palette) {
                const ir::ProjectIR* p =
                    parsed.value().package_alias.empty()
                        ? scope.project
                        : find_project(parsed.value().package_alias);
                if (!p) return std::nullopt;
                const ir::PaletteIR* pal = p->find_palette(parsed.value().resource_id);
                if (!pal) return std::nullopt;
                if (!parsed.value().member.empty()) {
                    if (auto col = lookup_palette_color(pal, parsed.value().member, scope)) {
                        return expr::ExprValue::color(*col);
                    }
                    return std::nullopt;
                }
                return expr::ExprValue::palette_ref(std::string(ref));
            }
            return std::nullopt;
        };

        return ctx;
    }

    void bind_graphic_params(const ir::GraphicIR& graphic,
                             const std::vector<ir::ParamBindingIR>& with_bindings,
                             const std::unordered_map<std::string, std::string>& cli_overrides,
                             const ScopeFrame& caller_scope, ScopeFrame& dst_scope,
                             const ir::ProjectIR& caller_proj, const SourceSpan& call_span) {
        std::unordered_set<std::string_view> declared_names;
        declared_names.reserve(graphic.params.size());
        for (const auto& decl : graphic.params) {
            declared_names.insert(decl.name);
        }

        std::unordered_map<std::string, const ir::ParamBindingIR*> with_map;
        for (const auto& b : with_bindings) {
            if (declared_names.count(b.name) == 0) {
                diags_.add_error("E406",
                                 "unknown parameter '" + b.name + "' for '" +
                                     graphic.canonical_id + "'",
                                 b.span);
                continue;
            }
            with_map[b.name] = &b;
        }

        auto caller_ctx = make_expr_ctx(caller_scope, expr::Axis::Horizontal, true);
        auto dst_ctx = make_expr_ctx(dst_scope, expr::Axis::Horizontal, true);

        for (const auto& decl : graphic.params) {
            std::string raw_text;
            SourceSpan val_span = decl.span;
            bool supplied = false;
            bool from_default = false;

            if (auto it = cli_overrides.find(decl.name); it != cli_overrides.end()) {
                raw_text = it->second;
                val_span = call_span;
                supplied = true;
            } else if (auto it = with_map.find(decl.name); it != with_map.end()) {
                raw_text = it->second->value.text;
                val_span = it->second->value.span;
                supplied = true;
            } else if (decl.default_value.has_value()) {
                raw_text = decl.default_value->text;
                val_span = decl.default_value->span;
                supplied = true;
                from_default = true;
            }

            if (!supplied) {
                diags_.add_error("E401", "missing required parameter '" + decl.name + "'",
                                 call_span);
                continue;
            }

            const expr::ExprContext& eval_ctx = from_default ? dst_ctx : caller_ctx;

            switch (decl.type) {
                case ir::ParamType::String: {
                    if (!from_default && raw_text.size() > 1 && raw_text[0] == '$' &&
                        raw_text[1] != '{') {
                        auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                        if (res.ok() && res.value().is_string()) {
                            dst_scope.params[decl.name] = res.value();
                        } else if (!res.ok()) {
                            diags_.append(res.take_diagnostics());
                        } else {
                            diags_.add_error("E402",
                                             "parameter '" + decl.name + "' expects String value",
                                             val_span);
                        }
                    } else if (!from_default && raw_text.find("${") != std::string::npos) {
                        auto res = expr::eval_interpolated_string(raw_text, val_span, eval_ctx);
                        diags_.append(res.take_diagnostics());
                        if (res.has_value()) {
                            dst_scope.params[decl.name] = expr::ExprValue::string(res.value());
                        }
                    } else {
                        dst_scope.params[decl.name] = expr::ExprValue::string(raw_text);
                    }
                    break;
                }
                case ir::ParamType::Palette: {
                    std::string pal_ref = raw_text;
                    if (!from_default && pal_ref.starts_with("$")) {
                        auto res = expr::eval_expression(pal_ref, val_span, eval_ctx);
                        if (res.ok() && res.value().is_palette_ref()) {
                            pal_ref = res.value().as_palette_ref().ref;
                        } else {
                            if (!res.ok()) diags_.append(res.take_diagnostics());
                            else {
                                diags_.add_error("E402",
                                                 "parameter '" + decl.name +
                                                     "' expects Palette value",
                                                 val_span);
                            }
                            break;
                        }
                    }
                    const ir::PaletteIR* pal = resolve_palette_ref(caller_proj, pal_ref, val_span);
                    if (pal) {
                        dst_scope.params[decl.name] = expr::ExprValue::palette_ref(pal_ref);
                        if (decl.name == "palette") {
                            dst_scope.active_palette = pal;
                        }
                    }
                    break;
                }
                case ir::ParamType::Length: {
                    auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                    if (res.ok() && (res.value().is_length() || res.value().is_number())) {
                        dst_scope.params[decl.name] = res.value();
                    } else {
                        if (!res.ok()) diags_.append(res.take_diagnostics());
                        diags_.add_error("E402",
                                         "parameter '" + decl.name + "' expects Length value",
                                         val_span);
                    }
                    break;
                }
                case ir::ParamType::Number: {
                    auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                    if (res.ok() && res.value().is_number()) {
                        dst_scope.params[decl.name] = res.value();
                    } else {
                        if (!res.ok()) diags_.append(res.take_diagnostics());
                        diags_.add_error("E402",
                                         "parameter '" + decl.name + "' expects Number value",
                                         val_span);
                    }
                    break;
                }
                case ir::ParamType::Color: {
                    auto res = expr::eval_color(raw_text, val_span, eval_ctx);
                    if (res.ok()) {
                        dst_scope.params[decl.name] = expr::ExprValue::color(res.value());
                    } else {
                        diags_.append(res.take_diagnostics());
                    }
                    break;
                }
                case ir::ParamType::Bool: {
                    auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                    if (res.ok() && res.value().is_bool()) {
                        dst_scope.params[decl.name] = res.value();
                    } else {
                        if (!res.ok()) diags_.append(res.take_diagnostics());
                        diags_.add_error("E402",
                                         "parameter '" + decl.name + "' expects Bool value",
                                         val_span);
                    }
                    break;
                }
                case ir::ParamType::Font:
                case ir::ParamType::Style: {
                    if (!from_default && raw_text.starts_with("$")) {
                        auto res = expr::eval_expression(raw_text, val_span, eval_ctx);
                        if (res.ok() && res.value().is_string()) {
                            dst_scope.params[decl.name] = res.value();
                        } else {
                            if (!res.ok()) diags_.append(res.take_diagnostics());
                            else {
                                diags_.add_error("E402",
                                                 "parameter '" + decl.name +
                                                     "' expects resource ref string",
                                                 val_span);
                            }
                        }
                    } else {
                        dst_scope.params[decl.name] = expr::ExprValue::string(raw_text);
                    }
                    break;
                }
            }
        }
    }

    std::optional<double> eval_length_prop(const ir::LengthProp& prop,
                                           const expr::ExprContext& ctx) {
        if (prop.is_literal()) return *prop.as_literal();
        auto res = expr::eval_length_px(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        return res.value();
    }

    std::optional<double> eval_number_prop(const ir::NumberProp& prop,
                                           const expr::ExprContext& ctx) {
        if (prop.is_literal()) return *prop.as_literal();
        auto res = expr::eval_expression(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok() || !res.value().is_number()) {
            if (!res.ok()) diags_.append(res.take_diagnostics());
            else diags_.add_error("E302", "expected numeric value", prop.span);
            return std::nullopt;
        }
        return res.value().as_number();
    }

    std::optional<double> eval_angle_prop(const ir::AngleProp& prop, const expr::ExprContext& ctx) {
        if (prop.is_literal()) return *prop.as_literal();
        auto res = expr::eval_angle_deg(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        return res.value();
    }

    std::optional<EvaluatedColor> eval_color_prop(const ir::ColorProp& prop,
                                                  const expr::ExprContext& ctx) {
        if (prop.is_literal()) {
            if (auto c = expr::parse_hex_color(*prop.as_literal())) return *c;
            diags_.add_error("E302", "invalid color literal '" + *prop.as_literal() + "'",
                             prop.span);
            return std::nullopt;
        }
        auto res = expr::eval_color(prop.as_expr()->text, prop.span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        return res.value();
    }

    std::string eval_string_prop(const ir::StringProp& prop, const expr::ExprContext& ctx) {
        if (prop.is_literal()) return *prop.as_literal();
        auto res = expr::eval_interpolated_string(prop.as_expr()->text, prop.span, ctx);
        diags_.append(res.take_diagnostics());
        return res.has_value() ? res.value() : std::string{};
    }

    const ir::TrackIR* find_track(const ScopeFrame& scope, std::string_view node_id,
                                  std::string_view prop_name) const noexcept {
        if (node_id.empty() || scope.tracks.empty()) return nullptr;
        std::string key;
        key.reserve(node_id.size() + 1 + prop_name.size());
        key.append(node_id);
        key.push_back('.');
        key.append(prop_name);
        auto it = scope.tracks.find(key);
        return it == scope.tracks.end() ? nullptr : it->second;
    }

    std::optional<double> eval_track_length(const ir::TrackIR& track, double sampled_time,
                                            const expr::ExprContext& ctx) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        auto ra = expr::eval_length_px(s.a->value.text, s.a->span, ctx);
        if (!ra.ok()) {
            diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value();
        auto rb = expr::eval_length_px(s.b->value.text, s.b->span, ctx);
        if (!rb.ok()) {
            diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        return ra.value() + (rb.value() - ra.value()) * s.eased_t;
    }

    std::optional<double> eval_track_number(const ir::TrackIR& track, double sampled_time,
                                            const expr::ExprContext& ctx) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        auto ra = expr::eval_expression(s.a->value.text, s.a->span, ctx);
        if (!ra.ok() || !ra.value().is_number()) {
            if (!ra.ok()) diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value().as_number();
        auto rb = expr::eval_expression(s.b->value.text, s.b->span, ctx);
        if (!rb.ok() || !rb.value().is_number()) {
            if (!rb.ok()) diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        return ra.value().as_number() +
               (rb.value().as_number() - ra.value().as_number()) * s.eased_t;
    }

    std::optional<double> eval_track_angle(const ir::TrackIR& track, double sampled_time,
                                           const expr::ExprContext& ctx) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        auto ra = expr::eval_angle_deg(s.a->value.text, s.a->span, ctx);
        if (!ra.ok()) {
            diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value();
        auto rb = expr::eval_angle_deg(s.b->value.text, s.b->span, ctx);
        if (!rb.ok()) {
            diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        return ra.value() + (rb.value() - ra.value()) * s.eased_t;
    }

    std::optional<EvaluatedColor> eval_track_color(const ir::TrackIR& track, double sampled_time,
                                                   const expr::ExprContext& ctx) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        auto ra = expr::eval_color(s.a->value.text, s.a->span, ctx);
        if (!ra.ok()) {
            diags_.append(ra.take_diagnostics());
            return std::nullopt;
        }
        if (s.a == s.b || s.eased_t == 0.0) return ra.value();
        auto rb = expr::eval_color(s.b->value.text, s.b->span, ctx);
        if (!rb.ok()) {
            diags_.append(rb.take_diagnostics());
            return std::nullopt;
        }
        auto lerp_u8 = [&](uint8_t c0, uint8_t c1) -> uint8_t {
            const double v =
                static_cast<double>(c0) + (static_cast<double>(c1) - static_cast<double>(c0)) * s.eased_t;
            return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
        };
        return EvaluatedColor{
            lerp_u8(ra.value().r, rb.value().r),
            lerp_u8(ra.value().g, rb.value().g),
            lerp_u8(ra.value().b, rb.value().b),
            lerp_u8(ra.value().a, rb.value().a),
        };
    }

    std::optional<double> eval_ratio_01_expr(std::string_view text, const SourceSpan& span,
                                             const expr::ExprContext& ctx) {
        auto res = expr::eval_expression(text, span, ctx);
        if (!res.ok()) {
            diags_.append(res.take_diagnostics());
            return std::nullopt;
        }
        double val = 0.0;
        if (res.value().is_number()) {
            val = res.value().as_number();
        } else if (res.value().is_length() &&
                   res.value().as_length().unit == expr::LengthUnit::Percent) {
            val = res.value().as_length().amount / 100.0;
        } else {
            diags_.add_error("E221",
                             "gradient stop offset expects a number in [0, 1] or percentage [0%, 100%]",
                             span);
            return std::nullopt;
        }
        if (val < -1e-6 || val > 1.0 + 1e-6) {
            diags_.add_error("E221", "gradient stop offset must be in [0, 1] (or 0%..100%)", span);
            return std::nullopt;
        }
        return std::clamp(val, 0.0, 1.0);
    }

    std::optional<double> eval_stop_offset_prop(const ir::NumberProp& prop,
                                                const expr::ExprContext& ctx) {
        if (prop.is_literal()) {
            const double val = *prop.as_literal();
            if (val < -1e-6 || val > 1.0 + 1e-6) {
                diags_.add_error("E221", "gradient stop offset must be in [0, 1] (or 0%..100%)",
                                 prop.span);
                return std::nullopt;
            }
            return std::clamp(val, 0.0, 1.0);
        }
        return eval_ratio_01_expr(prop.as_expr()->text, prop.span, ctx);
    }

    std::optional<double> eval_track_ratio_01(const ir::TrackIR& track, double sampled_time,
                                              const expr::ExprContext& ctx) {
        const KeyframeSample s = find_keyframe_sample(track, sampled_time);
        if (!s.a || !s.b) return std::nullopt;
        auto ra = eval_ratio_01_expr(s.a->value.text, s.a->span, ctx);
        if (!ra) return std::nullopt;
        if (s.a == s.b || s.eased_t == 0.0) return *ra;
        auto rb = eval_ratio_01_expr(s.b->value.text, s.b->span, ctx);
        if (!rb) return std::nullopt;
        return std::clamp(*ra + (*rb - *ra) * s.eased_t, 0.0, 1.0);
    }

    std::vector<EvaluatedColorStop> eval_gradient_stops(
        const std::vector<ir::GradientStopIR>& stops, const ScopeFrame& scope,
        std::string_view node_id, std::string_view track_prefix, const expr::ExprContext& hctx) {
        std::vector<EvaluatedColorStop> out;
        out.reserve(stops.size());
        double prev_off = -1.0;
        for (size_t i = 0; i < stops.size(); ++i) {
            const auto& st = stops[i];
            double off = 0.0;
            const std::string off_prop =
                track_prefix.empty() ? std::string{}
                                     : (std::string(track_prefix) + ".stops[" + std::to_string(i) +
                                        "].offset");
            if (const auto* tr = off_prop.empty() ? nullptr : find_track(scope, node_id, off_prop)) {
                off = eval_track_ratio_01(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
            } else {
                off = eval_stop_offset_prop(st.offset, hctx).value_or(0.0);
            }
            if (off + 1e-9 < prev_off) {
                diags_.add_error("E221",
                                 "gradient stop offsets must be monotonically non-decreasing",
                                 st.span);
            }
            prev_off = off;

            EvaluatedColor col{};
            const std::string col_prop =
                track_prefix.empty() ? std::string{}
                                     : (std::string(track_prefix) + ".stops[" + std::to_string(i) +
                                        "].color");
            if (const auto* tr = col_prop.empty() ? nullptr : find_track(scope, node_id, col_prop)) {
                if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) col = *c;
            } else {
                if (auto c = eval_color_prop(st.color, hctx)) col = *c;
            }
            out.push_back(EvaluatedColorStop{off, col});
        }
        return out;
    }

    bool resolve_and_probe_image(const ScopeFrame& scope, std::string_view src_text,
                                 const SourceSpan& span, fs::path& out_path, ImageSize& out_size) {
        if (src_text.empty()) {
            diags_.add_error("E315", "image 'src' cannot be empty", span);
            return false;
        }
        if (src_text.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(src_text, dep_aliases(*scope.project), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return false;
            }
            if (parsed.value().kind != pkg::RefKind::Asset) {
                diags_.add_error("E315",
                                 "image reference '" + std::string(src_text) +
                                     "' must use '@assets/...' or '@<dep>/assets/...'",
                                 span);
                return false;
            }
            const ir::ProjectIR* target_proj =
                parsed.value().package_alias.empty()
                    ? scope.project
                    : find_project(parsed.value().package_alias);
            if (!target_proj) {
                diags_.add_error("E320", "unknown package '" + parsed.value().package_alias + "'",
                                 span);
                return false;
            }
            auto resolved = pkg::resolve_contained_path(
                target_proj->root_dir / target_proj->manifest.paths.assets,
                parsed.value().resource_id, target_proj->root_dir, span);
            if (!resolved.ok()) {
                diags_.append(resolved.take_diagnostics());
                return false;
            }
            out_path = resolved.take_value();
        } else if (src_text.starts_with("./") || src_text.starts_with("../")) {
            const fs::path base =
                scope.source_dir.empty() ? scope.project->root_dir : scope.source_dir;
            auto resolved = pkg::resolve_contained_path(base, src_text, scope.project->root_dir,
                                                        span);
            if (!resolved.ok()) {
                diags_.append(resolved.take_diagnostics());
                return false;
            }
            out_path = resolved.take_value();
        } else {
            auto resolved = pkg::resolve_contained_path(scope.project->root_dir, src_text,
                                                        scope.project->root_dir, span);
            if (!resolved.ok()) {
                diags_.append(resolved.take_diagnostics());
                return false;
            }
            out_path = resolved.take_value();
        }

        std::error_code ec;
        if (!fs::exists(out_path, ec) || !fs::is_regular_file(out_path, ec)) {
            diags_.add_error("E315", "image file not found: '" + out_path.string() + "'", span);
            return false;
        }

        std::string ext = out_path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".svg") {
            diags_.add_error("E315",
                             "unsupported image format '" + ext +
                                 "' (expected .png, .jpg, .jpeg, or .svg)",
                             span);
            return false;
        }

        auto probed = prober_->probe(out_path);
        if (!probed.has_value() || probed->width <= 0.0 || probed->height <= 0.0) {
            diags_.add_error("E315",
                             "failed to read intrinsic dimensions of image '" + out_path.string() +
                                 "'",
                             span);
            return false;
        }
        out_size = *probed;
        return true;
    }

    double eval_align_ratio(const std::optional<ir::LengthProp>& prop, const ScopeFrame& scope,
                            expr::Axis axis, double default_val) {
        if (!prop.has_value()) return default_val;
        ScopeFrame unit_scope = scope;
        unit_scope.ref_w = 1.0;
        unit_scope.ref_h = 1.0;
        auto ctx = make_expr_ctx(unit_scope, axis, true);
        return std::clamp(eval_length_prop(*prop, ctx).value_or(default_val), 0.0, 1.0);
    }

    std::optional<EvaluatedPaint> eval_paint(const ir::PaintIR& paint,
                                             const WorldBounds& local_bounds,
                                             const ScopeFrame& scope, std::string_view node_id,
                                             std::string_view track_prefix) {
        ScopeFrame pscope = scope;
        pscope.ref_w = local_bounds.w;
        pscope.ref_h = local_bounds.h;
        auto hctx = make_expr_ctx(pscope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(pscope, expr::Axis::Vertical, true);
        auto dctx = make_expr_ctx(pscope, expr::Axis::Diagonal, true);

        auto track_for = [&](std::string_view suffix) -> const ir::TrackIR* {
            if (node_id.empty() || track_prefix.empty()) return nullptr;
            std::string full(track_prefix);
            full.push_back('.');
            full.append(suffix);
            return find_track(scope, node_id, full);
        };

        if (const auto* solid = std::get_if<ir::ColorProp>(&paint.value)) {
            if (auto c = eval_color_prop(*solid, hctx)) {
                return EvaluatedPaint{*c};
            }
            return std::nullopt;
        }

        if (const auto* lg = std::get_if<ir::LinearGradientIR>(&paint.value)) {
            EvaluatedLinearGradient out;
            out.spread = lg->spread;
            out.stops = eval_gradient_stops(lg->stops, scope, node_id, track_prefix, hctx);

            const auto* tr_fx = track_for("from.x");
            const auto* tr_fy = track_for("from.y");
            const auto* tr_tx = track_for("to.x");
            const auto* tr_ty = track_for("to.y");
            const bool use_from_to =
                (lg->from_x && lg->from_y && lg->to_x && lg->to_y) || tr_fx || tr_fy || tr_tx ||
                tr_ty;

            if (use_from_to) {
                const double x1 =
                    tr_fx ? eval_track_length(*tr_fx, scope.sampled_time_sec, hctx).value_or(0.0)
                          : (lg->from_x ? eval_length_prop(*lg->from_x, hctx).value_or(0.0) : 0.0);
                const double y1 =
                    tr_fy ? eval_track_length(*tr_fy, scope.sampled_time_sec, vctx).value_or(0.0)
                          : (lg->from_y ? eval_length_prop(*lg->from_y, vctx).value_or(0.0) : 0.0);
                const double x2 =
                    tr_tx ? eval_track_length(*tr_tx, scope.sampled_time_sec, hctx).value_or(local_bounds.w)
                          : (lg->to_x ? eval_length_prop(*lg->to_x, hctx).value_or(local_bounds.w)
                                      : local_bounds.w);
                const double y2 =
                    tr_ty ? eval_track_length(*tr_ty, scope.sampled_time_sec, vctx).value_or(0.0)
                          : (lg->to_y ? eval_length_prop(*lg->to_y, vctx).value_or(0.0) : 0.0);
                out.x1 = local_bounds.x + x1;
                out.y1 = local_bounds.y + y1;
                out.x2 = local_bounds.x + x2;
                out.y2 = local_bounds.y + y2;
            } else {
                double angle_deg = 0.0;
                if (const auto* tr_a = track_for("angle")) {
                    angle_deg = eval_track_angle(*tr_a, scope.sampled_time_sec, hctx).value_or(0.0);
                } else if (lg->angle) {
                    angle_deg = eval_angle_prop(*lg->angle, hctx).value_or(0.0);
                }
                const double rad = angle_deg * std::numbers::pi / 180.0;
                const double dx = std::cos(rad);
                const double dy = std::sin(rad);
                const double cx = local_bounds.x + local_bounds.w * 0.5;
                const double cy = local_bounds.y + local_bounds.h * 0.5;
                const double half_len =
                    0.5 * (std::fabs(dx) * local_bounds.w + std::fabs(dy) * local_bounds.h);
                out.x1 = cx - dx * half_len;
                out.y1 = cy - dy * half_len;
                out.x2 = cx + dx * half_len;
                out.y2 = cy + dy * half_len;
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* rg = std::get_if<ir::RadialGradientIR>(&paint.value)) {
            EvaluatedRadialGradient out;
            out.spread = rg->spread;
            out.stops = eval_gradient_stops(rg->stops, scope, node_id, track_prefix, hctx);

            const double def_cx = local_bounds.w * 0.5;
            const double def_cy = local_bounds.h * 0.5;
            const double def_r = 0.5 * std::hypot(local_bounds.w, local_bounds.h) / std::sqrt(2.0);

            double cx = def_cx;
            if (const auto* tr = track_for("center.x")) {
                cx = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(def_cx);
            } else if (rg->cx) {
                cx = eval_length_prop(*rg->cx, hctx).value_or(def_cx);
            }

            double cy = def_cy;
            if (const auto* tr = track_for("center.y")) {
                cy = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(def_cy);
            } else if (rg->cy) {
                cy = eval_length_prop(*rg->cy, vctx).value_or(def_cy);
            }

            double r = def_r;
            if (const auto* tr = track_for("r")) {
                r = eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(def_r);
            } else if (rg->r) {
                r = eval_length_prop(*rg->r, dctx).value_or(def_r);
            }

            double fx = cx;
            if (const auto* tr = track_for("focal.x")) {
                fx = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(cx);
            } else if (rg->fx) {
                fx = eval_length_prop(*rg->fx, hctx).value_or(cx);
            }

            double fy = cy;
            if (const auto* tr = track_for("focal.y")) {
                fy = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(cy);
            } else if (rg->fy) {
                fy = eval_length_prop(*rg->fy, vctx).value_or(cy);
            }

            double fr = 0.0;
            if (const auto* tr = track_for("fr")) {
                fr = eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(0.0);
            } else if (rg->fr) {
                fr = eval_length_prop(*rg->fr, dctx).value_or(0.0);
            }

            out.cx = local_bounds.x + cx;
            out.cy = local_bounds.y + cy;
            out.r = std::max(0.0, r);
            out.fx = local_bounds.x + fx;
            out.fy = local_bounds.y + fy;
            out.fr = std::max(0.0, fr);
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* cg = std::get_if<ir::ConicGradientIR>(&paint.value)) {
            EvaluatedConicGradient out;
            out.stops = eval_gradient_stops(cg->stops, scope, node_id, track_prefix, hctx);
            const double def_cx = local_bounds.w * 0.5;
            const double def_cy = local_bounds.h * 0.5;

            double cx = def_cx;
            if (const auto* tr = track_for("center.x")) {
                cx = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(def_cx);
            } else if (cg->cx) {
                cx = eval_length_prop(*cg->cx, hctx).value_or(def_cx);
            }

            double cy = def_cy;
            if (const auto* tr = track_for("center.y")) {
                cy = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(def_cy);
            } else if (cg->cy) {
                cy = eval_length_prop(*cg->cy, vctx).value_or(def_cy);
            }

            double angle = 0.0;
            if (const auto* tr = track_for("angle")) {
                angle = eval_track_angle(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
            } else if (cg->angle) {
                angle = eval_angle_prop(*cg->angle, hctx).value_or(0.0);
            }

            out.cx = local_bounds.x + cx;
            out.cy = local_bounds.y + cy;
            out.angle_deg = angle;
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* fg = std::get_if<ir::FreeformGradientIR>(&paint.value)) {
            EvaluatedFreeformGradient out;
            if (fg->power) {
                out.power = eval_number_prop(*fg->power, hctx).value_or(2.0);
                if (out.power <= 0.0) {
                    diags_.add_error("E221", "freeform gradient 'power' must be positive",
                                     fg->power->span);
                    out.power = 2.0;
                }
            }
            if (fg->background) {
                out.background = eval_color_prop(*fg->background, hctx);
            }
            out.points.reserve(fg->points.size());
            for (size_t i = 0; i < fg->points.size(); ++i) {
                const auto& pt = fg->points[i];
                const std::string pbase = "points[" + std::to_string(i) + "].";
                double px = 0.0;
                if (const auto* tr = track_for(pbase + "x")) {
                    px = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
                } else {
                    px = eval_length_prop(pt.x, hctx).value_or(0.0);
                }
                double py = 0.0;
                if (const auto* tr = track_for(pbase + "y")) {
                    py = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
                } else {
                    py = eval_length_prop(pt.y, vctx).value_or(0.0);
                }
                EvaluatedColor col{};
                if (const auto* tr = track_for(pbase + "color")) {
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) col = *c;
                } else {
                    if (auto c = eval_color_prop(pt.color, hctx)) col = *c;
                }
                double w = 1.0;
                if (const auto* tr = track_for(pbase + "weight")) {
                    w = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(1.0);
                } else if (pt.weight) {
                    w = eval_number_prop(*pt.weight, hctx).value_or(1.0);
                }
                double rad = 0.0;
                if (pt.radius) {
                    rad = std::max(0.0, eval_length_prop(*pt.radius, dctx).value_or(0.0));
                }
                out.points.push_back(
                    EvaluatedFreeformPoint{local_bounds.x + px, local_bounds.y + py, col, w, rad});
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* mg = std::get_if<ir::MeshGradientIR>(&paint.value)) {
            EvaluatedMeshGradient out;
            out.rows = mg->rows;
            out.cols = mg->cols;
            out.interpolation = mg->interpolation;
            out.points.reserve(mg->points.size());
            for (size_t i = 0; i < mg->points.size(); ++i) {
                const auto& pt = mg->points[i];
                const std::string pbase = "points[" + std::to_string(i) + "].";
                double px = 0.0;
                if (const auto* tr = track_for(pbase + "x")) {
                    px = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
                } else {
                    px = eval_length_prop(pt.x, hctx).value_or(0.0);
                }
                double py = 0.0;
                if (const auto* tr = track_for(pbase + "y")) {
                    py = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
                } else {
                    py = eval_length_prop(pt.y, vctx).value_or(0.0);
                }
                EvaluatedColor col{};
                if (const auto* tr = track_for(pbase + "color")) {
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) col = *c;
                } else {
                    if (auto c = eval_color_prop(pt.color, hctx)) col = *c;
                }
                out.points.push_back(
                    EvaluatedMeshPoint{local_bounds.x + px, local_bounds.y + py, col});
            }
            return EvaluatedPaint{std::move(out)};
        }

        if (const auto* img = std::get_if<ir::ImageFillIR>(&paint.value)) {
            EvaluatedImageFill out;
            out.fit = img->fit;
            out.filter = img->filter;
            const std::string src_str = eval_string_prop(img->src, hctx);
            ImageSize nat{};
            if (resolve_and_probe_image(scope, src_str, img->span, out.src_path, nat)) {
                out.natural_w = nat.width;
                out.natural_h = nat.height;
            }
            out.align_x = eval_align_ratio(img->align_x, scope, expr::Axis::Horizontal, 0.5);
            out.align_y = eval_align_ratio(img->align_y, scope, expr::Axis::Vertical, 0.5);

            if (const auto* tr = track_for("offset_x")) {
                out.offset_x = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
            } else if (img->offset_x) {
                out.offset_x = eval_length_prop(*img->offset_x, hctx).value_or(0.0);
            }
            if (const auto* tr = track_for("offset_y")) {
                out.offset_y = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
            } else if (img->offset_y) {
                out.offset_y = eval_length_prop(*img->offset_y, vctx).value_or(0.0);
            }
            if (const auto* tr = track_for("scale")) {
                out.scale = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(1.0);
            } else if (img->scale) {
                out.scale = eval_number_prop(*img->scale, hctx).value_or(1.0);
            }
            if (const auto* tr = track_for("rotate")) {
                out.rotate_deg = eval_track_angle(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
            } else if (img->rotate) {
                out.rotate_deg = eval_angle_prop(*img->rotate, hctx).value_or(0.0);
            }
            return EvaluatedPaint{std::move(out)};
        }

        return std::nullopt;
    }

    std::vector<EvaluatedEffect> eval_effects(const std::vector<ir::EffectIR>& ir_effects,
                                              const ScopeFrame& scope, std::string_view node_id) {
        std::vector<EvaluatedEffect> out;
        out.reserve(ir_effects.size());
        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, true);
        auto dctx = make_expr_ctx(scope, expr::Axis::Diagonal, true);

        for (size_t i = 0; i < ir_effects.size(); ++i) {
            const std::string prefix = "effects[" + std::to_string(i) + "].";
            auto tr_for = [&](std::string_view member) -> const ir::TrackIR* {
                return find_track(scope, node_id, prefix + std::string(member));
            };

            auto eval_shadow_offset = [&](const auto& s_ir, double def_oy, double& out_ox,
                                          double& out_oy) {
                const auto* tr_ox = tr_for("offset_x");
                const auto* tr_oy = tr_for("offset_y");
                const auto* tr_ang = tr_for("angle");
                const auto* tr_dist = tr_for("distance");
                if (s_ir.angle || s_ir.distance || tr_ang || tr_dist) {
                    const double ang_deg =
                        tr_ang ? eval_track_angle(*tr_ang, scope.sampled_time_sec, hctx).value_or(90.0)
                               : (s_ir.angle ? eval_angle_prop(*s_ir.angle, hctx).value_or(90.0)
                                             : 90.0);
                    const double dist =
                        tr_dist ? eval_track_length(*tr_dist, scope.sampled_time_sec, dctx).value_or(def_oy)
                                : (s_ir.distance
                                       ? eval_length_prop(*s_ir.distance, dctx).value_or(def_oy)
                                       : def_oy);
                    const double rad = ang_deg * std::numbers::pi / 180.0;
                    out_ox = dist * std::cos(rad);
                    out_oy = dist * std::sin(rad);
                } else {
                    out_ox = tr_ox ? eval_track_length(*tr_ox, scope.sampled_time_sec, hctx).value_or(0.0)
                                   : (s_ir.offset_x ? eval_length_prop(*s_ir.offset_x, hctx).value_or(0.0)
                                                    : 0.0);
                    out_oy = tr_oy ? eval_track_length(*tr_oy, scope.sampled_time_sec, vctx).value_or(def_oy)
                                   : (s_ir.offset_y ? eval_length_prop(*s_ir.offset_y, vctx).value_or(def_oy)
                                                    : def_oy);
                }
            };

            if (const auto* ds = std::get_if<ir::DropShadowEffectIR>(&ir_effects[i].value)) {
                EvaluatedDropShadow e;
                if (const auto* tr = tr_for("color")) {
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) e.color = *c;
                } else if (ds->color) {
                    if (auto c = eval_color_prop(*ds->color, hctx)) e.color = *c;
                }
                if (const auto* tr = tr_for("opacity")) {
                    e.opacity = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(0.5);
                } else if (ds->opacity) {
                    e.opacity = eval_number_prop(*ds->opacity, hctx).value_or(0.5);
                }
                eval_shadow_offset(*ds, 8.0, e.offset_x, e.offset_y);
                if (const auto* tr = tr_for("blur")) {
                    e.blur = std::max(0.0, eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(12.0));
                } else if (ds->blur) {
                    e.blur = std::max(0.0, eval_length_prop(*ds->blur, dctx).value_or(12.0));
                }
                if (ds->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*ds->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* is = std::get_if<ir::InnerShadowEffectIR>(&ir_effects[i].value)) {
                EvaluatedInnerShadow e;
                if (const auto* tr = tr_for("color")) {
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) e.color = *c;
                } else if (is->color) {
                    if (auto c = eval_color_prop(*is->color, hctx)) e.color = *c;
                }
                if (const auto* tr = tr_for("opacity")) {
                    e.opacity = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(0.5);
                } else if (is->opacity) {
                    e.opacity = eval_number_prop(*is->opacity, hctx).value_or(0.5);
                }
                eval_shadow_offset(*is, 4.0, e.offset_x, e.offset_y);
                if (const auto* tr = tr_for("blur")) {
                    e.blur = std::max(0.0, eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(10.0));
                } else if (is->blur) {
                    e.blur = std::max(0.0, eval_length_prop(*is->blur, dctx).value_or(10.0));
                }
                if (is->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*is->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* og = std::get_if<ir::OuterGlowEffectIR>(&ir_effects[i].value)) {
                EvaluatedOuterGlow e;
                e.self_color = og->self_color;
                if (const auto* tr = tr_for("color")) {
                    e.self_color = false;
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) e.color = *c;
                } else if (!og->self_color && og->color) {
                    if (auto c = eval_color_prop(*og->color, hctx)) e.color = *c;
                }
                if (const auto* tr = tr_for("opacity")) {
                    e.opacity = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(0.8);
                } else if (og->opacity) {
                    e.opacity = eval_number_prop(*og->opacity, hctx).value_or(0.8);
                }
                if (const auto* tr = tr_for("blur")) {
                    e.blur = std::max(0.0, eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(16.0));
                } else if (og->blur) {
                    e.blur = std::max(0.0, eval_length_prop(*og->blur, dctx).value_or(16.0));
                }
                if (og->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*og->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* ig = std::get_if<ir::InnerGlowEffectIR>(&ir_effects[i].value)) {
                EvaluatedInnerGlow e;
                if (const auto* tr = tr_for("color")) {
                    if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) e.color = *c;
                } else if (ig->color) {
                    if (auto c = eval_color_prop(*ig->color, hctx)) e.color = *c;
                }
                if (const auto* tr = tr_for("opacity")) {
                    e.opacity = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(0.6);
                } else if (ig->opacity) {
                    e.opacity = eval_number_prop(*ig->opacity, hctx).value_or(0.6);
                }
                if (const auto* tr = tr_for("blur")) {
                    e.blur = std::max(0.0, eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(14.0));
                } else if (ig->blur) {
                    e.blur = std::max(0.0, eval_length_prop(*ig->blur, dctx).value_or(14.0));
                }
                if (ig->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*ig->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            } else if (const auto* bl = std::get_if<ir::BlurEffectIR>(&ir_effects[i].value)) {
                EvaluatedBlur e;
                e.direction = bl->direction;
                if (const auto* tr = tr_for("sigma")) {
                    e.sigma = std::max(0.0, eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(0.0));
                } else if (const auto* trb = tr_for("blur")) {
                    e.sigma = std::max(0.0, eval_track_length(*trb, scope.sampled_time_sec, dctx).value_or(0.0));
                } else {
                    e.sigma = std::max(0.0, eval_length_prop(bl->sigma, dctx).value_or(0.0));
                }
                if (bl->quality) {
                    e.quality = std::clamp(
                        static_cast<int>(std::lround(eval_number_prop(*bl->quality, hctx).value_or(50.0))),
                        0, 100);
                }
                out.push_back(EvaluatedEffect{e});
            }
        }
        return out;
    }

    void validate_effect_track(const EvaluatedNode& node, const ir::TrackIR& track,
                               const ir::ParsedEffectTrackProp& eprop) {
        if (eprop.index >= node.effects.size()) {
            diags_.add_error("E218",
                             "effect index " + std::to_string(eprop.index) +
                                 " out of range on node '" + node.id + "'",
                             track.span);
            return;
        }
        const auto& eff = node.effects[eprop.index].value;
        const auto f = eprop.field;
        bool valid = false;
        if (std::holds_alternative<EvaluatedDropShadow>(eff) ||
            std::holds_alternative<EvaluatedInnerShadow>(eff)) {
            valid = (f == ir::EffectTrackField::Blur || f == ir::EffectTrackField::Opacity ||
                     f == ir::EffectTrackField::Color || f == ir::EffectTrackField::OffsetX ||
                     f == ir::EffectTrackField::OffsetY || f == ir::EffectTrackField::Distance ||
                     f == ir::EffectTrackField::Angle);
        } else if (std::holds_alternative<EvaluatedOuterGlow>(eff) ||
                   std::holds_alternative<EvaluatedInnerGlow>(eff)) {
            valid = (f == ir::EffectTrackField::Blur || f == ir::EffectTrackField::Opacity ||
                     f == ir::EffectTrackField::Color);
        } else if (std::holds_alternative<EvaluatedBlur>(eff)) {
            valid = (f == ir::EffectTrackField::Sigma || f == ir::EffectTrackField::Blur);
        }
        if (!valid) {
            diags_.add_error("E218",
                             "effect property '" + track.property_name +
                                 "' is not valid for effect[" + std::to_string(eprop.index) +
                                 "] on node '" + node.id + "'",
                             track.span);
        }
    }

    void validate_gradient_track(const EvaluatedNode& node, const ir::TrackIR& track,
                                 const ir::ParsedGradientTrackProp& gprop) {
        const EvaluatedPaint* paint = nullptr;
        auto pick_paint = [&](const std::optional<EvaluatedPaint>& f,
                              const std::optional<EvaluatedStroke>& s) {
            if (gprop.target == ir::GradientTrackTarget::Fill) {
                paint = f ? &(*f) : nullptr;
            } else {
                paint = s ? &s->color : nullptr;
            }
        };
        if (const auto* p = std::get_if<EvaluatedRect>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedCircle>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedEllipse>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedLine>(&node.payload)) pick_paint(std::nullopt, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedPolygon>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedPath>(&node.payload)) pick_paint(p->fill, p->stroke);
        else if (const auto* p = std::get_if<EvaluatedText>(&node.payload)) pick_paint(p->fill, p->stroke);

        if (!paint || paint->is_solid()) {
            diags_.add_error("E218",
                             "gradient track '" + track.property_name + "' on node '" + node.id +
                                 "' requires a gradient paint",
                             track.span);
            return;
        }

        const auto f = gprop.field;
        if (const auto* lg = std::get_if<EvaluatedLinearGradient>(&paint->value)) {
            if (f == ir::GradientTrackField::StopColor || f == ir::GradientTrackField::StopOffset) {
                if (gprop.index >= lg->stops.size()) {
                    diags_.add_error("E218",
                                     "gradient stop index " + std::to_string(gprop.index) +
                                         " out of range on node '" + node.id + "'",
                                     track.span);
                }
            } else if (f != ir::GradientTrackField::Angle && f != ir::GradientTrackField::FromX &&
                       f != ir::GradientTrackField::FromY && f != ir::GradientTrackField::ToX &&
                       f != ir::GradientTrackField::ToY) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for linear gradient on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* rg = std::get_if<EvaluatedRadialGradient>(&paint->value)) {
            if (f == ir::GradientTrackField::StopColor || f == ir::GradientTrackField::StopOffset) {
                if (gprop.index >= rg->stops.size()) {
                    diags_.add_error("E218",
                                     "gradient stop index " + std::to_string(gprop.index) +
                                         " out of range on node '" + node.id + "'",
                                     track.span);
                }
            } else if (f != ir::GradientTrackField::CenterX && f != ir::GradientTrackField::CenterY &&
                       f != ir::GradientTrackField::R && f != ir::GradientTrackField::FocalX &&
                       f != ir::GradientTrackField::FocalY && f != ir::GradientTrackField::Fr) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for radial gradient on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* cg = std::get_if<EvaluatedConicGradient>(&paint->value)) {
            if (f == ir::GradientTrackField::StopColor || f == ir::GradientTrackField::StopOffset) {
                if (gprop.index >= cg->stops.size()) {
                    diags_.add_error("E218",
                                     "gradient stop index " + std::to_string(gprop.index) +
                                         " out of range on node '" + node.id + "'",
                                     track.span);
                }
            } else if (f != ir::GradientTrackField::CenterX && f != ir::GradientTrackField::CenterY &&
                       f != ir::GradientTrackField::Angle) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for conic gradient on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* fg = std::get_if<EvaluatedFreeformGradient>(&paint->value)) {
            if (f != ir::GradientTrackField::PointColor && f != ir::GradientTrackField::PointX &&
                f != ir::GradientTrackField::PointY && f != ir::GradientTrackField::PointWeight) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for freeform gradient on node '" + node.id +
                                     "'",
                                 track.span);
            } else if (gprop.index >= fg->points.size()) {
                diags_.add_error("E218",
                                 "freeform point index " + std::to_string(gprop.index) +
                                     " out of range on node '" + node.id + "'",
                                 track.span);
            }
        } else if (const auto* mg = std::get_if<EvaluatedMeshGradient>(&paint->value)) {
            if (f != ir::GradientTrackField::PointColor && f != ir::GradientTrackField::PointX &&
                f != ir::GradientTrackField::PointY) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for mesh gradient on node '" + node.id + "'",
                                 track.span);
            } else if (gprop.index >= mg->points.size()) {
                diags_.add_error("E218",
                                 "mesh point index " + std::to_string(gprop.index) +
                                     " out of range on node '" + node.id + "'",
                                 track.span);
            }
        } else if (std::holds_alternative<EvaluatedImageFill>(paint->value)) {
            if (f != ir::GradientTrackField::OffsetX && f != ir::GradientTrackField::OffsetY &&
                f != ir::GradientTrackField::Scale && f != ir::GradientTrackField::Rotate) {
                diags_.add_error("E218",
                                 "property '" + track.property_name +
                                     "' is not valid for image fill on node '" + node.id + "'",
                                 track.span);
            }
        }
    }

    std::optional<EvaluatedPaint> resolve_fill(const std::optional<ir::PaintIR>& node_fill,
                                               const ir::StyleIR* base_style,
                                               const WorldBounds& local_bounds,
                                               const ScopeFrame& scope, std::string_view node_id,
                                               const expr::ExprContext& hctx) {
        if (const auto* tr = find_track(scope, node_id, "fill")) {
            if (auto c = eval_track_color(*tr, scope.sampled_time_sec, hctx)) {
                return EvaluatedPaint{*c};
            }
            return std::nullopt;
        }
        if (node_fill) {
            return eval_paint(*node_fill, local_bounds, scope, node_id, "fill");
        }
        if (base_style && base_style->fill) {
            return eval_paint(*base_style->fill, local_bounds, scope, node_id, "fill");
        }
        return std::nullopt;
    }

    std::optional<EvaluatedStroke> resolve_stroke(const std::optional<ir::StrokeIR>& node_stroke,
                                                  const ir::StyleIR* base_style,
                                                  const WorldBounds& local_bounds,
                                                  const ScopeFrame& scope,
                                                  std::string_view node_id) {
        const ir::StrokeIR* style_stroke =
            (base_style && base_style->stroke) ? &(*base_style->stroke) : nullptr;
        const auto* tr_color = find_track(scope, node_id, "stroke.color");
        const auto* tr_width = find_track(scope, node_id, "stroke.width");
        const auto* tr_doff = find_track(scope, node_id, "stroke.dash_offset");
        if (!node_stroke && !style_stroke && !tr_color && !tr_width && !tr_doff) {
            return std::nullopt;
        }

        EvaluatedStroke out;
        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto dctx = make_expr_ctx(scope, expr::Axis::Diagonal, true);

        if (tr_color) {
            if (auto c = eval_track_color(*tr_color, scope.sampled_time_sec, hctx)) {
                out.color = EvaluatedPaint{*c};
            }
        } else if (node_stroke && node_stroke->color) {
            if (auto p = eval_paint(*node_stroke->color, local_bounds, scope, node_id,
                                    "stroke.color")) {
                out.color = std::move(*p);
            }
        } else if (style_stroke && style_stroke->color) {
            if (auto p = eval_paint(*style_stroke->color, local_bounds, scope, node_id,
                                    "stroke.color")) {
                out.color = std::move(*p);
            }
        }

        if (tr_width) {
            if (auto w = eval_track_length(*tr_width, scope.sampled_time_sec, dctx)) out.width = *w;
        } else if (node_stroke && node_stroke->width) {
            if (auto w = eval_length_prop(*node_stroke->width, dctx)) out.width = *w;
        } else if (style_stroke && style_stroke->width) {
            if (auto w = eval_length_prop(*style_stroke->width, dctx)) out.width = *w;
        }

        if (node_stroke && !node_stroke->cap.empty()) out.cap = node_stroke->cap;
        else if (style_stroke && !style_stroke->cap.empty()) out.cap = style_stroke->cap;

        if (node_stroke && !node_stroke->join.empty()) out.join = node_stroke->join;
        else if (style_stroke && !style_stroke->join.empty()) out.join = style_stroke->join;

        const auto* dash_src =
            (node_stroke && !node_stroke->dash.empty())
                ? &node_stroke->dash
                : ((style_stroke && !style_stroke->dash.empty()) ? &style_stroke->dash : nullptr);
        if (dash_src) {
            out.dash.reserve(dash_src->size());
            for (const auto& d : *dash_src) {
                out.dash.push_back(std::max(0.0, eval_length_prop(d, dctx).value_or(0.0)));
            }
        }
        if (tr_doff) {
            out.dash_offset = eval_track_length(*tr_doff, scope.sampled_time_sec, dctx).value_or(0.0);
        } else if (node_stroke && node_stroke->dash_offset) {
            out.dash_offset = eval_length_prop(*node_stroke->dash_offset, dctx).value_or(0.0);
        } else if (style_stroke && style_stroke->dash_offset) {
            out.dash_offset = eval_length_prop(*style_stroke->dash_offset, dctx).value_or(0.0);
        }

        return out;
    }

    fs::path resolve_font_path(const ScopeFrame& scope, std::string_view font_ref,
                               const SourceSpan& span) {
        if (font_ref.empty()) return {};
        if (font_ref.starts_with("@")) {
            auto parsed = pkg::parse_at_ref(font_ref, dep_aliases(*scope.project), span);
            if (!parsed.ok()) {
                diags_.append(parsed.take_diagnostics());
                return {};
            }
            const ir::ProjectIR* p =
                parsed.value().package_alias.empty()
                    ? scope.project
                    : find_project(parsed.value().package_alias);
            if (!p) return {};
            const auto* fdecl = p->find_font(parsed.value().resource_id);
            if (!fdecl) {
                diags_.add_error("E310", "unknown font '" + std::string(font_ref) + "'", span);
                return {};
            }
            if (fdecl->source == ir::FontSource::File) {
                auto r = font_resolver_.resolve_file_font(p->root_dir, fdecl->path, span);
                diags_.append(r.take_diagnostics());
                return r.has_value() ? r.value().file_path : fs::path{};
            }
            auto r = font_resolver_.resolve_system_font(fdecl->family, fdecl->weight, fdecl->italic,
                                                        span, options_.strict);
            diags_.append(r.take_diagnostics());
            return r.has_value() ? r.value().file_path : fs::path{};
        }
        auto r = font_resolver_.resolve_file_font(scope.project->root_dir, font_ref, span);
        diags_.append(r.take_diagnostics());
        return r.has_value() ? r.value().file_path : fs::path{};
    }

    void eval_custom_anchors(const std::vector<ir::AnchorDeclIR>& decls,
                             const WorldBounds& local_bounds, const ScopeFrame& scope,
                             std::vector<EvaluatedAnchor>& out) {
        ScopeFrame anchor_scope = scope;
        anchor_scope.ref_w = local_bounds.w;
        anchor_scope.ref_h = local_bounds.h;
        auto hctx = make_expr_ctx(anchor_scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(anchor_scope, expr::Axis::Vertical, true);
        for (const auto& a : decls) {
            double ax = eval_length_prop(a.x, hctx).value_or(0.0);
            double ay = eval_length_prop(a.y, vctx).value_or(0.0);
            Vec2 local_pt{local_bounds.x + ax, local_bounds.y + ay};
            out.push_back(EvaluatedAnchor{a.name, local_pt, local_pt});
        }
    }

    std::vector<EvaluatedNode> evaluate_node_list(const std::vector<ir::NodeIR>& ir_nodes,
                                                  const ScopeFrame& scope, int depth,
                                                  bool allow_artboard_anchor) {
        if (depth > kMaxRecursionDepth) {
            diags_.add_error("E403", "maximum component/group recursion depth exceeded", {});
            return {};
        }

        std::vector<PendingNode> pending;
        pending.reserve(ir_nodes.size());

        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, true);
        auto dctx = make_expr_ctx(scope, expr::Axis::Diagonal, true);

        for (const auto& ir_node : ir_nodes) {
            PendingNode pn;
            pn.node.id = ir_node.id;
            pn.anchor_link = ir_node.anchor_link;

            // Optional style defaults (strict E311 on unknown style reference).
            const ir::StyleIR* base_style = nullptr;
            if (ir_node.style_ref.has_value()) {
                auto parsed = pkg::parse_at_ref(*ir_node.style_ref, dep_aliases(*scope.project),
                                                ir_node.span);
                if (!parsed.ok()) {
                    diags_.append(parsed.take_diagnostics());
                } else {
                    const ir::ProjectIR* p =
                        parsed.value().package_alias.empty()
                            ? scope.project
                            : find_project(parsed.value().package_alias);
                    if (!p) {
                        diags_.add_error("E311",
                                         "unknown package '" + parsed.value().package_alias +
                                             "' in style '" + *ir_node.style_ref + "'",
                                         ir_node.span);
                    } else {
                        base_style = p->find_style(parsed.value().resource_id);
                        if (!base_style) {
                            diags_.add_error("E311",
                                             "unknown style '" + *ir_node.style_ref + "'",
                                             ir_node.span);
                        }
                    }
                }
            }

            if (const auto* tr = find_track(scope, ir_node.id, "x")) {
                pn.local_x = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
            } else if (ir_node.x) {
                pn.local_x = eval_length_prop(*ir_node.x, hctx).value_or(0.0);
            }
            if (const auto* tr = find_track(scope, ir_node.id, "y")) {
                pn.local_y = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
            } else if (ir_node.y) {
                pn.local_y = eval_length_prop(*ir_node.y, vctx).value_or(0.0);
            }
            if (const auto* tr = find_track(scope, ir_node.id, "rotate")) {
                pn.local_rotate = eval_track_angle(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
            } else if (ir_node.rotate) {
                pn.local_rotate = eval_angle_prop(*ir_node.rotate, hctx).value_or(0.0);
            }
            if (const auto* tr = find_track(scope, ir_node.id, "scale_x")) {
                pn.local_sx = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(1.0);
            } else if (ir_node.scale_x) {
                pn.local_sx = eval_number_prop(*ir_node.scale_x, hctx).value_or(1.0);
            }
            if (const auto* tr = find_track(scope, ir_node.id, "scale_y")) {
                pn.local_sy = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(1.0);
            } else if (ir_node.scale_y) {
                pn.local_sy = eval_number_prop(*ir_node.scale_y, hctx).value_or(1.0);
            }
            if (const auto* tr = find_track(scope, ir_node.id, "opacity")) {
                pn.node.opacity = eval_track_number(*tr, scope.sampled_time_sec, hctx).value_or(1.0);
            } else if (ir_node.opacity) {
                pn.node.opacity = eval_number_prop(*ir_node.opacity, hctx).value_or(1.0);
            } else if (base_style && base_style->opacity) {
                pn.node.opacity = eval_number_prop(*base_style->opacity, hctx).value_or(1.0);
            }
            if (ir_node.visible) {
                if (ir_node.visible->is_literal()) {
                    pn.node.visible = *ir_node.visible->as_literal();
                } else {
                    auto res = expr::eval_expression(ir_node.visible->as_expr()->text,
                                                     ir_node.visible->span, hctx);
                    if (!res.ok()) {
                        diags_.append(res.take_diagnostics());
                    } else if (!res.value().is_bool()) {
                        diags_.add_error("E302", "'visible' expects a boolean value",
                                         ir_node.visible->span);
                    } else {
                        pn.node.visible = res.value().as_bool();
                    }
                }
            }

            if (ir_node.blend.has_value()) {
                pn.node.blend = *ir_node.blend;
            } else if (base_style && base_style->blend.has_value()) {
                pn.node.blend = *base_style->blend;
            }
            if (!ir_node.effects.empty()) {
                pn.node.effects = eval_effects(ir_node.effects, scope, ir_node.id);
            } else if (base_style && !base_style->effects.empty()) {
                pn.node.effects = eval_effects(base_style->effects, scope, ir_node.id);
            }
            if (ir_node.clip_path.has_value()) {
                pn.node.clip_path_cmds = parse_svg_path_d(*ir_node.clip_path);
            }
            if (ir_node.clip_node) {
                std::vector<ir::NodeIR> single{*ir_node.clip_node};
                auto ev = evaluate_node_list(single, scope, depth + 1, false);
                if (!ev.empty()) {
                    pn.node.clip_node = std::make_shared<EvaluatedNode>(std::move(ev.front()));
                }
            }
            if (ir_node.mask.has_value() && ir_node.mask->node) {
                std::vector<ir::NodeIR> single{*ir_node.mask->node};
                auto ev = evaluate_node_list(single, scope, depth + 1, false);
                if (!ev.empty()) {
                    EvaluatedMask em;
                    em.method = ir_node.mask->method;
                    em.node = std::make_shared<EvaluatedNode>(std::move(ev.front()));
                    pn.node.mask = std::move(em);
                }
            }

            if (const auto* r = std::get_if<ir::RectIR>(&ir_node.payload)) {
                pn.node.type_name = "rect";
                EvaluatedRect er;
                if (const auto* tr = find_track(scope, ir_node.id, "width")) {
                    er.width = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
                } else {
                    er.width = eval_length_prop(r->width, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "height")) {
                    er.height = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
                } else {
                    er.height = eval_length_prop(r->height, vctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "rx")) {
                    er.rx = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
                } else if (r->rx) {
                    er.rx = eval_length_prop(*r->rx, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "ry")) {
                    er.ry = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
                } else if (r->ry) {
                    er.ry = eval_length_prop(*r->ry, vctx).value_or(0.0);
                }
                pn.node.local_bounds = WorldBounds{0.0, 0.0, er.width, er.height};
                er.fill = resolve_fill(r->fill, base_style, pn.node.local_bounds, scope, ir_node.id,
                                       hctx);
                er.stroke = resolve_stroke(r->stroke, base_style, pn.node.local_bounds, scope,
                                           ir_node.id);
                pn.node.payload = std::move(er);
            } else if (const auto* c = std::get_if<ir::CircleIR>(&ir_node.payload)) {
                pn.node.type_name = "circle";
                EvaluatedCircle ec;
                if (const auto* tr = find_track(scope, ir_node.id, "r")) {
                    ec.r = eval_track_length(*tr, scope.sampled_time_sec, dctx).value_or(0.0);
                } else {
                    ec.r = eval_length_prop(c->r, dctx).value_or(0.0);
                }
                pn.node.local_bounds = WorldBounds{0.0, 0.0, ec.r * 2.0, ec.r * 2.0};
                ec.fill = resolve_fill(c->fill, base_style, pn.node.local_bounds, scope, ir_node.id,
                                       hctx);
                ec.stroke = resolve_stroke(c->stroke, base_style, pn.node.local_bounds, scope,
                                           ir_node.id);
                pn.node.payload = std::move(ec);
            } else if (const auto* e = std::get_if<ir::EllipseIR>(&ir_node.payload)) {
                pn.node.type_name = "ellipse";
                EvaluatedEllipse ee;
                if (const auto* tr = find_track(scope, ir_node.id, "rx")) {
                    ee.rx = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
                } else {
                    ee.rx = eval_length_prop(e->rx, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "ry")) {
                    ee.ry = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
                } else {
                    ee.ry = eval_length_prop(e->ry, vctx).value_or(0.0);
                }
                pn.node.local_bounds = WorldBounds{0.0, 0.0, ee.rx * 2.0, ee.ry * 2.0};
                ee.fill = resolve_fill(e->fill, base_style, pn.node.local_bounds, scope, ir_node.id,
                                       hctx);
                ee.stroke = resolve_stroke(e->stroke, base_style, pn.node.local_bounds, scope,
                                           ir_node.id);
                pn.node.payload = std::move(ee);
            } else if (const auto* l = std::get_if<ir::LineIR>(&ir_node.payload)) {
                pn.node.type_name = "line";
                EvaluatedLine el;
                el.x1 = eval_length_prop(l->x1, hctx).value_or(0.0);
                el.y1 = eval_length_prop(l->y1, vctx).value_or(0.0);
                el.x2 = eval_length_prop(l->x2, hctx).value_or(0.0);
                el.y2 = eval_length_prop(l->y2, vctx).value_or(0.0);
                const double min_x = std::min(el.x1, el.x2);
                const double min_y = std::min(el.y1, el.y2);
                pn.node.local_bounds =
                    WorldBounds{min_x, min_y, std::fabs(el.x2 - el.x1), std::fabs(el.y2 - el.y1)};
                el.stroke = resolve_stroke(l->stroke, base_style, pn.node.local_bounds, scope,
                                           ir_node.id);
                pn.node.payload = std::move(el);
            } else if (const auto* poly = std::get_if<ir::PolygonIR>(&ir_node.payload)) {
                pn.node.type_name = "polygon";
                EvaluatedPolygon ep;
                bool any = false;
                double min_x = 0, max_x = 0, min_y = 0, max_y = 0;
                for (const auto& pt : poly->points) {
                    double px = eval_length_prop(pt.x, hctx).value_or(0.0);
                    double py = eval_length_prop(pt.y, vctx).value_or(0.0);
                    ep.points.push_back(Vec2{px, py});
                    if (!any) {
                        min_x = max_x = px;
                        min_y = max_y = py;
                        any = true;
                    } else {
                        min_x = std::min(min_x, px);
                        max_x = std::max(max_x, px);
                        min_y = std::min(min_y, py);
                        max_y = std::max(max_y, py);
                    }
                }
                pn.node.local_bounds =
                    any ? WorldBounds{min_x, min_y, max_x - min_x, max_y - min_y} : WorldBounds{};
                ep.fill = resolve_fill(poly->fill, base_style, pn.node.local_bounds, scope,
                                       ir_node.id, hctx);
                ep.stroke = resolve_stroke(poly->stroke, base_style, pn.node.local_bounds, scope,
                                           ir_node.id);
                pn.node.payload = std::move(ep);
            } else if (const auto* path = std::get_if<ir::PathIR>(&ir_node.payload)) {
                pn.node.type_name = "path";
                EvaluatedPath ep;
                if (path->path.is_svg_d()) {
                    ep.commands = parse_svg_path_d(std::get<ir::RawExpr>(path->path.data).text);
                } else {
                    for (const auto& cmd : std::get<std::vector<ir::PathCommandIR>>(path->path.data)) {
                        ep.commands.push_back(EvaluatedPathCommand{
                            cmd.op,
                            eval_number_prop(cmd.x1, hctx).value_or(0.0),
                            eval_number_prop(cmd.y1, vctx).value_or(0.0),
                            eval_number_prop(cmd.x2, hctx).value_or(0.0),
                            eval_number_prop(cmd.y2, vctx).value_or(0.0),
                            eval_number_prop(cmd.x, hctx).value_or(0.0),
                            eval_number_prop(cmd.y, vctx).value_or(0.0),
                        });
                    }
                }
                pn.node.local_bounds = compute_path_bounds(ep.commands);
                ep.fill = resolve_fill(path->fill, base_style, pn.node.local_bounds, scope,
                                       ir_node.id, hctx);
                ep.stroke = resolve_stroke(path->stroke, base_style, pn.node.local_bounds, scope,
                                           ir_node.id);
                pn.node.payload = std::move(ep);
            } else if (const auto* txt = std::get_if<ir::TextIR>(&ir_node.payload)) {
                pn.node.type_name = "text";
                EvaluatedText et;
                et.content = eval_string_prop(txt->content, hctx);
                if (txt->size) et.size_px = eval_length_prop(*txt->size, vctx).value_or(16.0);
                else if (base_style && base_style->font_size) {
                    et.size_px = eval_length_prop(*base_style->font_size, vctx).value_or(16.0);
                }
                if (txt->font) et.font_path = resolve_font_path(scope, *txt->font, ir_node.span);
                else if (base_style && base_style->font) {
                    et.font_path = resolve_font_path(scope, *base_style->font, ir_node.span);
                }
                const TextBounds tb = measurer_->measure(et.font_path, et.size_px, et.content);
                pn.node.local_bounds = WorldBounds{tb.x, tb.y, tb.w, tb.h};
                et.fill = resolve_fill(txt->fill, base_style, pn.node.local_bounds, scope,
                                       ir_node.id, hctx);
                et.stroke = resolve_stroke(txt->stroke, base_style, pn.node.local_bounds, scope,
                                           ir_node.id);
                pn.node.payload = std::move(et);
            } else if (const auto* img = std::get_if<ir::ImageIR>(&ir_node.payload)) {
                pn.node.type_name = "image";
                EvaluatedImage ei;
                ei.fit = img->fit;
                ei.filter = img->filter;
                const std::string src = eval_string_prop(img->src, hctx);
                ImageSize nat{};
                if (resolve_and_probe_image(scope, src, ir_node.span, ei.src_path, nat)) {
                    ei.natural_w = nat.width;
                    ei.natural_h = nat.height;
                }
                const auto* tr_w = find_track(scope, ir_node.id, "width");
                const auto* tr_h = find_track(scope, ir_node.id, "height");
                const bool has_w = tr_w || img->width.has_value();
                const bool has_h = tr_h || img->height.has_value();
                if (has_w) {
                    ei.width = tr_w ? eval_track_length(*tr_w, scope.sampled_time_sec, hctx).value_or(0.0)
                                    : eval_length_prop(*img->width, hctx).value_or(0.0);
                }
                if (has_h) {
                    ei.height = tr_h ? eval_track_length(*tr_h, scope.sampled_time_sec, vctx).value_or(0.0)
                                     : eval_length_prop(*img->height, vctx).value_or(0.0);
                }
                if (!has_w && !has_h) {
                    ei.width = ei.natural_w;
                    ei.height = ei.natural_h;
                } else if (has_w && !has_h && ei.natural_w > 0.0) {
                    ei.height = ei.width * (ei.natural_h / ei.natural_w);
                } else if (!has_w && has_h && ei.natural_h > 0.0) {
                    ei.width = ei.height * (ei.natural_w / ei.natural_h);
                }
                ei.align_x = eval_align_ratio(img->align_x, scope, expr::Axis::Horizontal, 0.5);
                ei.align_y = eval_align_ratio(img->align_y, scope, expr::Axis::Vertical, 0.5);
                pn.node.local_bounds = WorldBounds{0.0, 0.0, ei.width, ei.height};
                pn.node.payload = std::move(ei);
            } else if (const auto* grp = std::get_if<ir::GroupIR>(&ir_node.payload)) {
                pn.node.type_name = "group";
                ScopeFrame child_scope = scope;
                double explicit_w = 0.0, explicit_h = 0.0;
                bool has_explicit = false;
                const auto* tr_w = find_track(scope, ir_node.id, "width");
                const auto* tr_h = find_track(scope, ir_node.id, "height");
                if ((grp->width || tr_w) && (grp->height || tr_h)) {
                    explicit_w =
                        tr_w ? eval_track_length(*tr_w, scope.sampled_time_sec, hctx).value_or(0.0)
                             : eval_length_prop(*grp->width, hctx).value_or(0.0);
                    explicit_h =
                        tr_h ? eval_track_length(*tr_h, scope.sampled_time_sec, vctx).value_or(0.0)
                             : eval_length_prop(*grp->height, vctx).value_or(0.0);
                    child_scope.ref_w = explicit_w;
                    child_scope.ref_h = explicit_h;
                    has_explicit = true;
                }
                EvaluatedGroup eg;
                if (const auto* tr = find_track(scope, ir_node.id, "rx")) {
                    eg.rx = eval_track_length(*tr, scope.sampled_time_sec, hctx).value_or(0.0);
                } else if (grp->rx) {
                    eg.rx = eval_length_prop(*grp->rx, hctx).value_or(0.0);
                }
                if (const auto* tr = find_track(scope, ir_node.id, "ry")) {
                    eg.ry = eval_track_length(*tr, scope.sampled_time_sec, vctx).value_or(0.0);
                } else if (grp->ry) {
                    eg.ry = eval_length_prop(*grp->ry, vctx).value_or(0.0);
                }
                if (grp->clip) {
                    if (!has_explicit) {
                        diags_.add_error(
                            "E221",
                            "group with 'clip: true' requires explicit 'width' and 'height'",
                            ir_node.span);
                    } else {
                        eg.clip_to_bounds = true;
                        eg.clip_w = explicit_w;
                        eg.clip_h = explicit_h;
                    }
                }
                eg.children = evaluate_node_list(grp->children, child_scope, depth + 1, false);
                WorldBounds b{};
                if (has_explicit) {
                    b = WorldBounds{0.0, 0.0, explicit_w, explicit_h};
                } else {
                    for (const auto& ch : eg.children) {
                        b = union_bounds(b, ch.local_transform.transform_bounds(ch.local_bounds));
                    }
                }
                pn.node.local_bounds = b;
                pn.node.payload = std::move(eg);
            } else if (const auto* use = std::get_if<ir::UseIR>(&ir_node.payload)) {
                pn.node.type_name = "group";
                auto comp = resolve_graphic_ref(*scope.project, scope.graphic_id, use->ref,
                                                use->ref_span);
                EvaluatedGroup eg;
                WorldBounds comp_bounds{};
                if (comp.has_value()) {
                    const std::string cycle_key =
                        comp->first->root_dir.string() + "::" + comp->second->canonical_id;
                    if (active_components_.count(cycle_key) > 0) {
                        diags_.add_error("E403",
                                         "circular component instantiation involving '" + use->ref +
                                             "'",
                                         use->ref_span);
                    } else {
                        active_components_.insert(cycle_key);
                        ScopeFrame comp_scope;
                        comp_scope.project = comp->first;
                        comp_scope.graphic_id = comp->second->canonical_id;
                        comp_scope.source_dir = fs::path(comp->second->source_file).parent_path();
                        comp_scope.active_palette = scope.active_palette;
                        comp_scope.ref_w = scope.ref_w;
                        comp_scope.ref_h = scope.ref_h;

                        bind_graphic_params(*comp->second, use->with, {}, scope, comp_scope,
                                            *scope.project, use->ref_span);
                        for (const auto& sb : use->slots) {
                            comp_scope.slots[sb.name] = &sb;
                        }

                        if (comp->second->bounds.has_value()) {
                            auto cw = eval_length_prop(
                                          comp->second->bounds->width,
                                          make_expr_ctx(comp_scope, expr::Axis::Horizontal, true))
                                          .value_or(0.0);
                            auto ch = eval_length_prop(
                                          comp->second->bounds->height,
                                          make_expr_ctx(comp_scope, expr::Axis::Vertical, true))
                                          .value_or(0.0);
                            comp_scope.ref_w = cw;
                            comp_scope.ref_h = ch;
                            comp_bounds = WorldBounds{0.0, 0.0, cw, ch};
                        }

                        eg.children =
                            evaluate_node_list(comp->second->nodes, comp_scope, depth + 1, false);
                        if (comp_bounds.empty()) {
                            for (const auto& ch : eg.children) {
                                comp_bounds = union_bounds(
                                    comp_bounds,
                                    ch.local_transform.transform_bounds(ch.local_bounds));
                            }
                        }
                        eval_custom_anchors(comp->second->anchors, comp_bounds, comp_scope,
                                            pn.node.anchors);
                        active_components_.erase(cycle_key);
                    }
                }
                pn.node.local_bounds = comp_bounds;
                pn.node.payload = std::move(eg);
            } else if (const auto* slot = std::get_if<ir::SlotIR>(&ir_node.payload)) {
                pn.node.type_name = "group";
                EvaluatedGroup eg;
                if (auto it = scope.slots.find(slot->name); it != scope.slots.end()) {
                    ScopeFrame slot_scope = scope;
                    if (slot_owner_project_) {
                        slot_scope.project = slot_owner_project_;
                        slot_scope.graphic_id = slot_owner_graphic_id_;
                    }
                    eg.children =
                        evaluate_node_list(it->second->nodes, slot_scope, depth + 1, false);
                } else {
                    eg.children = evaluate_node_list(slot->fallback, scope, depth + 1, false);
                }
                WorldBounds sb{};
                for (const auto& ch : eg.children) {
                    sb = union_bounds(sb, ch.local_transform.transform_bounds(ch.local_bounds));
                }
                pn.node.local_bounds = sb;
                pn.node.payload = std::move(eg);
            }

            eval_custom_anchors(ir_node.anchors, pn.node.local_bounds, scope, pn.node.anchors);
            pending.push_back(std::move(pn));
        }

        // Solve named anchors (`pin` & `attach`) topologically within this sibling scope.
        return solve_scope_anchors(pending, scope, allow_artboard_anchor);
    }

    std::vector<EvaluatedNode> solve_scope_anchors(std::vector<PendingNode>& pending,
                                                   const ScopeFrame& scope,
                                                   bool allow_artboard_anchor) {
        std::unordered_map<std::string, size_t> id_to_idx;
        for (size_t i = 0; i < pending.size(); ++i) {
            if (!pending[i].node.id.empty()) {
                id_to_idx[pending[i].node.id] = i;
            }
        }

        // 0 = unvisited, 1 = visiting (in stack), 2 = resolved
        std::vector<int> state(pending.size(), 0);
        std::vector<size_t> stack;

        auto hctx = make_expr_ctx(scope, expr::Axis::Horizontal, true);
        auto vctx = make_expr_ctx(scope, expr::Axis::Vertical, true);

        auto resolve_one = [&](auto&& self, size_t idx) -> void {
            if (state[idx] == 2) return;
            state[idx] = 1;
            stack.push_back(idx);

            PendingNode& pn = pending[idx];
            if (!pn.anchor_link.has_value()) {
                pn.node.local_transform = Matrix3x3::multiply(
                    Matrix3x3::translate(pn.local_x, pn.local_y),
                    Matrix3x3::multiply(Matrix3x3::rotate_deg(pn.local_rotate),
                                        Matrix3x3::scale(pn.local_sx, pn.local_sy)));
                stack.pop_back();
                state[idx] = 2;
                return;
            }

            const ir::AnchorLinkIR& link = *pn.anchor_link;
            Matrix3x3 target_transform = Matrix3x3::identity();
            std::optional<Vec2> target_local_anchor;

            if (link.target_node_id == "artboard" && allow_artboard_anchor) {
                target_local_anchor =
                    builtin_anchor(WorldBounds{0.0, 0.0, artboard_w_, artboard_h_},
                                   link.target_anchor);
                if (!target_local_anchor.has_value()) {
                    diags_.add_error("E405",
                                     "unknown artboard anchor '" + link.target_anchor + "'",
                                     link.span);
                }
            } else {
                auto it = id_to_idx.find(link.target_node_id);
                if (it == id_to_idx.end()) {
                    diags_.add_error("E405",
                                     "unknown anchor target node '" + link.target_node_id + "'",
                                     link.span);
                } else {
                    const size_t dep = it->second;
                    if (state[dep] == 1) {
                        // Cycle detected! Build readable cycle path.
                        std::string cycle;
                        bool in_cycle = false;
                        for (size_t sidx : stack) {
                            if (sidx == dep) in_cycle = true;
                            if (in_cycle) {
                                if (!cycle.empty()) cycle += " -> ";
                                cycle += pending[sidx].node.id;
                            }
                        }
                        cycle += " -> " + pending[dep].node.id;
                        diags_.add_error("E404", "circular anchor dependency: " + cycle, link.span);
                    } else {
                        self(self, dep);
                        target_transform = pending[dep].node.local_transform;
                        target_local_anchor =
                            find_node_local_anchor(pending[dep].node, link.target_anchor);
                        if (!target_local_anchor.has_value()) {
                            diags_.add_error("E405",
                                             "unknown anchor '" + link.target_node_id + "." +
                                                 link.target_anchor + "'",
                                             link.span);
                        }
                    }
                }
            }

            const Vec2 self_anchor =
                find_node_local_anchor(pn.node, link.self_anchor).value_or(Vec2{0.0, 0.0});
            const double off_x =
                link.offset_x ? eval_length_prop(*link.offset_x, hctx).value_or(0.0) : 0.0;
            const double off_y =
                link.offset_y ? eval_length_prop(*link.offset_y, vctx).value_or(0.0) : 0.0;

            if (target_local_anchor.has_value()) {
                const Matrix3x3 local_rs =
                    Matrix3x3::multiply(Matrix3x3::rotate_deg(pn.local_rotate),
                                        Matrix3x3::scale(pn.local_sx, pn.local_sy));
                const Matrix3x3 pivot_shift = Matrix3x3::translate(-self_anchor.x, -self_anchor.y);

                if (link.mode == ir::AnchorMode::Pin) {
                    // Position-only: aligns self_anchor to target anchor's transformed position + offset
                    // without inheriting target's rotation or scale.
                    const Vec2 target_pos = target_transform.transform_point(*target_local_anchor);
                    pn.node.local_transform = Matrix3x3::multiply(
                        Matrix3x3::translate(target_pos.x + off_x, target_pos.y + off_y),
                        Matrix3x3::multiply(local_rs, pivot_shift));
                } else {
                    // Attach (rigid joint): inherits target's full translation, rotation, and scale!
                    const Matrix3x3 at_socket = Matrix3x3::multiply(
                        target_transform,
                        Matrix3x3::translate(target_local_anchor->x + off_x,
                                             target_local_anchor->y + off_y));
                    pn.node.local_transform =
                        Matrix3x3::multiply(at_socket, Matrix3x3::multiply(local_rs, pivot_shift));
                }
            } else {
                pn.node.local_transform = Matrix3x3::translate(pn.local_x, pn.local_y);
            }

            stack.pop_back();
            state[idx] = 2;
        };

        for (size_t i = 0; i < pending.size(); ++i) {
            resolve_one(resolve_one, i);
        }

        std::vector<EvaluatedNode> out;
        out.reserve(pending.size());
        for (auto& pn : pending) {
            out.push_back(std::move(pn.node));
        }
        return out;
    }

    const ir::ProjectIR& root_project_;
    const EvalOptions& options_;
    FallbackTextMeasurer fallback_measurer_;
    const ITextMeasurer* measurer_ = nullptr;
    DefaultImageProber default_prober_;
    const IImageProber* prober_ = nullptr;
    fonts::FontResolver font_resolver_;
    pkg::Lockfile lockfile_;

    std::unordered_map<std::string, std::unique_ptr<ir::ProjectIR>> owned_deps_;
    std::unordered_map<std::string, const ir::ProjectIR*> projects_;
    std::unordered_set<std::string> loading_dirs_;
    std::unordered_set<std::string> active_components_;

    const ir::PaletteIR* default_palette_ = nullptr;
    const ir::ProjectIR* slot_owner_project_ = nullptr;
    std::string slot_owner_graphic_id_;
    double dpi_ = 96.0;
    double artboard_w_ = 0.0;
    double artboard_h_ = 0.0;
    Diagnostics diags_;
};

} // namespace

Result<EvaluatedScene> evaluate_project(const ir::ProjectIR& root_project,
                                        const EvalOptions& options) {
    SceneEvaluator evaluator(root_project, options);
    return evaluator.run();
}

} // namespace codlustrator::eval
