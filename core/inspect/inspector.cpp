#include "inspect/inspector.h"

#include "expr/evaluator.h"
#include "fonts/sfnt_reader.h"
#include "loader/project_loader.h"
#include "pkg/import_resolver.h"
#include "pkg/lockfile.h"
#include "pkg/package_manager.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codlustrator::inspect {

namespace {

struct FlatNode {
    std::string id;
    std::string type_name;
    eval::WorldBounds bounds;
    double opacity = 1.0;
    bool visible = true;
    size_t child_count = 0;
    double rotate_deg = 0.0;
    double scale_x = 1.0;
    double scale_y = 1.0;
    std::string fill_summary;
    std::string stroke_summary;
    std::optional<eval::EvaluatedPathSample> path_sample;
    std::optional<double> line_advance_px;
    std::optional<double> text_path_length;
    std::optional<std::string> text_path_overflow_mode;
    std::optional<bool> text_path_clipped;
};

const char* text_path_overflow_name(ir::TextPathOverflow mode) noexcept {
    switch (mode) {
        case ir::TextPathOverflow::Wrap: return "wrap";
        case ir::TextPathOverflow::Extend: return "extend";
        case ir::TextPathOverflow::Clip:
        case ir::TextPathOverflow::Auto: return "clip";
    }
    return "clip";
}

bool glob_match(std::string_view pat, std::string_view text) noexcept {
    size_t pi = 0;
    size_t ti = 0;
    size_t star_pi = std::string_view::npos;
    size_t star_ti = 0;
    while (ti < text.size()) {
        if (pi < pat.size() && (pat[pi] == '?' || pat[pi] == text[ti])) {
            ++pi;
            ++ti;
        } else if (pi < pat.size() && pat[pi] == '*') {
            star_pi = pi++;
            star_ti = ti;
        } else if (star_pi != std::string_view::npos) {
            pi = star_pi + 1;
            ti = ++star_ti;
        } else {
            return false;
        }
    }
    while (pi < pat.size() && pat[pi] == '*') ++pi;
    return pi == pat.size();
}

bool matches_filter(std::string_view filter, std::string_view qualified_id) noexcept {
    if (filter.empty()) return true;
    if (filter.find_first_of("*?") != std::string_view::npos) {
        return glob_match(filter, qualified_id);
    }
    return qualified_id.starts_with(filter);
}

bool is_expanded_container(const eval::EvaluatedNode& n) noexcept {
    return n.type_name == "pattern" || n.type_name == "polymesh" || n.type_name == "use";
}

struct FlatAnchor {
    std::string node_id;
    std::string anchor_name;
    eval::Vec2 world_pos;
};

std::string fmt_num(double v) {
    if (std::fabs(v) < 1e-9) v = 0.0;
    const double rounded = std::round(v * 100.0) / 100.0;
    if (std::fabs(rounded - std::round(rounded)) < 1e-9) {
        return std::to_string(static_cast<int64_t>(std::llround(rounded)));
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.2f", rounded);
    std::string s(buf);
    while (s.size() > 1 && s.back() == '0' && s.find('.') != std::string::npos) {
        s.pop_back();
    }
    if (!s.empty() && s.back() == '.') {
        s.pop_back();
    }
    return s;
}

std::string quote_toon_cell(std::string_view sv) {
    bool needs_quote = sv.empty() || sv.front() == ' ' || sv.back() == ' ';
    if (!needs_quote && sv.find("//") != std::string_view::npos) {
        needs_quote = true;
    }
    if (!needs_quote) {
        for (char c : sv) {
            if (c == ',' || c == '"' || c == '\n' || c == '\r' || c == ':' || c == '[' ||
                c == ']' || c == '{' || c == '}' || c == '\\') {
                needs_quote = true;
                break;
            }
        }
    }
    if (!needs_quote) return std::string(sv);
    std::string out = "\"";
    for (char c : sv) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string escape_json(std::string_view sv) {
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

std::string summarize_color(const eval::EvaluatedColor& c) {
    char buf[16];
    if (c.a == 255) {
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
    } else {
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", c.r, c.g, c.b, c.a);
    }
    return std::string(buf);
}

std::string summarize_paint(const eval::EvaluatedPaint& p) {
    if (const auto* c = p.as_solid()) {
        return summarize_color(*c);
    }
    if (const auto* lg = std::get_if<eval::EvaluatedLinearGradient>(&p.value)) {
        return "linear(" + std::to_string(lg->stops.size()) + " stops)";
    }
    if (const auto* rg = std::get_if<eval::EvaluatedRadialGradient>(&p.value)) {
        return "radial(" + std::to_string(rg->stops.size()) + " stops)";
    }
    if (const auto* cg = std::get_if<eval::EvaluatedConicGradient>(&p.value)) {
        return "conic(" + std::to_string(cg->stops.size()) + " stops)";
    }
    if (const auto* fg = std::get_if<eval::EvaluatedFreeformGradient>(&p.value)) {
        return "freeform(" + std::to_string(fg->points.size()) + " pts)";
    }
    if (const auto* mg = std::get_if<eval::EvaluatedMeshGradient>(&p.value)) {
        return "mesh(" + std::to_string(mg->rows) + "x" + std::to_string(mg->cols) + ")";
    }
    if (const auto* img = std::get_if<eval::EvaluatedImageFill>(&p.value)) {
        const std::string fname = img->src_path.filename().string();
        return "image(" + (fname.empty() ? img->src_path.string() : fname) + ")";
    }
    return "none";
}

std::string summarize_stroke(const std::optional<eval::EvaluatedStroke>& st) {
    if (!st.has_value() || st->width <= 0.0) return "none";
    std::string out = fmt_num(st->width) + "px " + summarize_paint(st->color);
    if (!st->brush_ref.empty()) {
        out += " brush(" + st->brush_ref;
        if (st->resolved_variant > 0) {
            out += "#" + std::to_string(st->resolved_variant);
        }
        out += ")";
    }
    if (st->align != ir::StrokeAlign::Center) {
        out += " ";
        switch (st->align) {
            case ir::StrokeAlign::Inside: out += "inside"; break;
            case ir::StrokeAlign::Outside: out += "outside"; break;
            case ir::StrokeAlign::Left: out += "left"; break;
            case ir::StrokeAlign::Right: out += "right"; break;
            case ir::StrokeAlign::Center: break;
        }
    }
    if (st->order == ir::StrokeOrder::Under) out += " under";
    if (!st->dash.empty()) out += " dashed";
    return out;
}

void extract_node_paints(const eval::EvaluatedNode& n, std::string& fill_out,
                         std::string& stroke_out) {
    fill_out = "none";
    stroke_out = "none";
    auto apply = [&](const std::optional<eval::EvaluatedPaint>& f,
                     const std::optional<eval::EvaluatedStroke>& s) {
        if (f.has_value()) fill_out = summarize_paint(*f);
        stroke_out = summarize_stroke(s);
    };
    if (const auto* p = std::get_if<eval::EvaluatedRect>(&n.payload)) apply(p->fill, p->stroke);
    else if (const auto* p = std::get_if<eval::EvaluatedCircle>(&n.payload)) apply(p->fill, p->stroke);
    else if (const auto* p = std::get_if<eval::EvaluatedEllipse>(&n.payload)) apply(p->fill, p->stroke);
    else if (const auto* p = std::get_if<eval::EvaluatedLine>(&n.payload)) apply(std::nullopt, p->stroke);
    else if (const auto* p = std::get_if<eval::EvaluatedPolygon>(&n.payload)) apply(p->fill, p->stroke);
    else if (const auto* p = std::get_if<eval::EvaluatedPath>(&n.payload)) apply(p->fill, p->stroke);
    else if (const auto* p = std::get_if<eval::EvaluatedText>(&n.payload)) apply(p->fill, p->stroke);
    else if (const auto* p = std::get_if<eval::EvaluatedImage>(&n.payload)) {
        const std::string fname = p->src_path.filename().string();
        fill_out = "image(" + (fname.empty() ? p->src_path.string() : fname) + ")";
    }
}

void decompose_local_transform(const eval::Matrix3x3& m, double& out_rot_deg, double& out_sx,
                               double& out_sy) noexcept {
    out_sx = std::hypot(m.e11, m.e21);
    out_sy = std::hypot(m.e12, m.e22);
    const double det = m.e11 * m.e22 - m.e12 * m.e21;
    if (det < 0.0) out_sy = -out_sy;
    out_rot_deg =
        (out_sx > 1e-9) ? (std::atan2(m.e21, m.e11) * 180.0 / std::numbers::pi) : 0.0;
}

void flatten_nodes(const std::vector<eval::EvaluatedNode>& nodes, const std::string& prefix,
                   size_t current_depth, const InspectOptions& opts,
                   std::vector<FlatNode>& out_nodes, std::vector<FlatAnchor>& out_anchors,
                   size_t& anon_counter) {
    for (const auto& n : nodes) {
        const std::string local_id =
            n.id.empty() ? ("_anon_" + std::to_string(anon_counter++)) : n.id;
        const std::string qualified_id = prefix.empty() ? local_id : (prefix + "." + local_id);

        const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload);
        if (matches_filter(opts.filter, qualified_id)) {
            FlatNode fn;
            fn.id = qualified_id;
            fn.type_name = n.type_name;
            fn.bounds = n.world_bounds;
            fn.opacity = n.opacity;
            fn.visible = n.visible;
            fn.child_count = grp ? grp->children.size() : 0;
            decompose_local_transform(n.local_transform, fn.rotate_deg, fn.scale_x, fn.scale_y);
            extract_node_paints(n, fn.fill_summary, fn.stroke_summary);
            fn.path_sample = n.path_sample;
            if (const auto* txt = std::get_if<eval::EvaluatedText>(&n.payload)) {
                fn.line_advance_px = txt->line_advance_px;
                if (txt->on_path) {
                    fn.text_path_length = txt->path_length;
                    fn.text_path_overflow_mode = text_path_overflow_name(txt->path_overflow_mode);
                    fn.text_path_clipped = txt->path_clipped;
                }
            }
            out_nodes.push_back(std::move(fn));

            for (const auto& a : n.anchors) {
                out_anchors.push_back(FlatAnchor{qualified_id, a.name, a.world_pos});
            }
        }

        if (grp) {
            const bool depth_ok = (opts.max_depth == 0 || current_depth < opts.max_depth);
            const bool collapsed = opts.summary && is_expanded_container(n);
            if (depth_ok && !collapsed) {
                flatten_nodes(grp->children, qualified_id, current_depth + 1, opts, out_nodes,
                              out_anchors, anon_counter);
            }
        }
    }
}

struct BoundsSample {
    std::string qualified_id;
    eval::WorldBounds bounds;
    bool outside = false;
};

bool bounds_outside_artboard(const eval::WorldBounds& b, double ab_w, double ab_h) noexcept {
    constexpr double kEps = 0.5;
    if (b.empty()) return false;
    return b.x < -kEps || b.y < -kEps || (b.x + b.w) > ab_w + kEps || (b.y + b.h) > ab_h + kEps;
}

void collect_checked_bounds(const std::vector<eval::EvaluatedNode>& nodes,
                            const std::string& prefix, double ab_w, double ab_h,
                            bool inside_clipped_ancestor, size_t& anon_counter,
                            std::vector<BoundsSample>& out) {
    for (const auto& n : nodes) {
        const std::string local_id =
            n.id.empty() ? ("_anon_" + std::to_string(anon_counter++)) : n.id;
        const std::string qualified_id = prefix.empty() ? local_id : (prefix + "." + local_id);

        if (!n.visible || n.opacity <= 0.0) {
            continue;
        }

        const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload);
        const bool node_clips = (grp && grp->clip_to_bounds) || n.clip_node != nullptr;

        const bool should_check = !inside_clipped_ancestor && (!grp || node_clips);
        if (should_check && !n.world_bounds.empty()) {
            out.push_back(BoundsSample{qualified_id, n.world_bounds,
                                       bounds_outside_artboard(n.world_bounds, ab_w, ab_h)});
        }

        if (grp) {
            collect_checked_bounds(grp->children, qualified_id, ab_w, ab_h,
                                   inside_clipped_ancestor || node_clips, anon_counter, out);
        }
    }
}

bool id_matches_animated_spatial(std::string_view qid,
                                 const std::vector<std::string>& animated_nodes) noexcept {
    for (const auto& aid : animated_nodes) {
        if (qid == aid) return true;
        if (qid.size() > aid.size() && qid.starts_with(aid) && qid[aid.size()] == '.') {
            return true;
        }
    }
    return false;
}

std::string format_toon(const eval::EvaluatedScene& scene, const std::vector<FlatNode>& nodes,
                        const std::vector<FlatAnchor>& anchors, const InspectOptions& opts) {
    std::string out;
    out += "artboard:\n";
    out += "  width: " + fmt_num(scene.artboard_w) + "\n";
    out += "  height: " + fmt_num(scene.artboard_h) + "\n";
    out += "  clip: " + std::string(scene.artboard_clip ? "true" : "false") + "\n";
    out += "  dpi: " + fmt_num(scene.dpi) + "\n";
    out += "  time: " + fmt_num(scene.time_sec) + "\n";
    out += "  palette: " +
           (scene.active_palette_id.empty() ? "null" : quote_toon_cell(scene.active_palette_id)) +
           "\n";

    bool any_path_sample = false;
    bool any_line_advance = false;
    bool any_text_path = false;
    if (opts.include_details) {
        for (const auto& n : nodes) {
            if (n.path_sample.has_value()) any_path_sample = true;
            if (n.line_advance_px.has_value()) any_line_advance = true;
            if (n.text_path_length.has_value()) any_text_path = true;
        }
    }

    std::string cols = "id,type,x,y,w,h,opacity,visible";
    if (opts.summary) cols += ",children";
    if (opts.include_details) cols += ",rotate,scale_x,scale_y,fill,stroke";
    if (any_path_sample) cols += ",sample_x,sample_y,tangent_deg";
    if (any_line_advance) cols += ",line_advance_px";
    if (any_text_path) cols += ",path_length,path_overflow,clipped";

    out += "nodes[" + std::to_string(nodes.size()) + "]{" + cols + "}:\n";
    for (const auto& n : nodes) {
        out += "  " + quote_toon_cell(n.id) + "," + n.type_name + "," + fmt_num(n.bounds.x) + "," +
               fmt_num(n.bounds.y) + "," + fmt_num(n.bounds.w) + "," + fmt_num(n.bounds.h) + "," +
               fmt_num(n.opacity) + "," + (n.visible ? "true" : "false");
        if (opts.summary) {
            out += "," + std::to_string(n.child_count);
        }
        if (opts.include_details) {
            out += "," + fmt_num(n.rotate_deg) + "," + fmt_num(n.scale_x) + "," +
                   fmt_num(n.scale_y) + "," + quote_toon_cell(n.fill_summary) + "," +
                   quote_toon_cell(n.stroke_summary);
        }
        if (any_path_sample) {
            if (n.path_sample.has_value()) {
                out += "," + fmt_num(n.path_sample->world_point.x) + "," +
                       fmt_num(n.path_sample->world_point.y) + "," +
                       fmt_num(n.path_sample->world_tangent_deg);
            } else {
                out += ",null,null,null";
            }
        }
        if (any_line_advance) {
            out += "," + (n.line_advance_px.has_value() ? fmt_num(*n.line_advance_px) : "null");
        }
        if (any_text_path) {
            if (n.text_path_length.has_value()) {
                out += "," + fmt_num(*n.text_path_length) + "," +
                       n.text_path_overflow_mode.value_or("clip") + "," +
                       (n.text_path_clipped.value_or(false) ? "true" : "false");
            } else {
                out += ",null,null,null";
            }
        }
        out += "\n";
    }

    if (opts.include_anchors) {
        out += "anchors[" + std::to_string(anchors.size()) + "]{node,anchor,x,y}:\n";
        for (const auto& a : anchors) {
            out += "  " + quote_toon_cell(a.node_id) + "," + quote_toon_cell(a.anchor_name) + "," +
                   fmt_num(a.world_pos.x) + "," + fmt_num(a.world_pos.y) + "\n";
        }
    }

    return out;
}

std::string format_json(const eval::EvaluatedScene& scene, const std::vector<FlatNode>& nodes,
                        const std::vector<FlatAnchor>& anchors, const InspectOptions& opts) {
    std::string out;
    out += "{\n";
    out += "  \"artboard\": {\n";
    out += "    \"width\": " + fmt_num(scene.artboard_w) + ",\n";
    out += "    \"height\": " + fmt_num(scene.artboard_h) + ",\n";
    out += "    \"clip\": " + std::string(scene.artboard_clip ? "true" : "false") + ",\n";
    out += "    \"dpi\": " + fmt_num(scene.dpi) + ",\n";
    out += "    \"time\": " + fmt_num(scene.time_sec) + ",\n";
    out += "    \"palette\": " +
           (scene.active_palette_id.empty() ? "null" : escape_json(scene.active_palette_id)) +
           "\n";
    out += "  },\n";

    out += "  \"nodes\": [";
    if (!nodes.empty()) out += "\n";
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        out += "    {\"id\": " + escape_json(n.id) + ", \"type\": " + escape_json(n.type_name) +
               ", \"x\": " + fmt_num(n.bounds.x) + ", \"y\": " + fmt_num(n.bounds.y) +
               ", \"w\": " + fmt_num(n.bounds.w) + ", \"h\": " + fmt_num(n.bounds.h) +
               ", \"opacity\": " + fmt_num(n.opacity) +
               ", \"visible\": " + (n.visible ? "true" : "false");
        if (opts.summary) {
            out += ", \"children\": " + std::to_string(n.child_count);
        }
        if (opts.include_details) {
            out += ", \"rotate\": " + fmt_num(n.rotate_deg) +
                   ", \"scale_x\": " + fmt_num(n.scale_x) +
                   ", \"scale_y\": " + fmt_num(n.scale_y) +
                   ", \"fill\": " + escape_json(n.fill_summary) +
                   ", \"stroke\": " + escape_json(n.stroke_summary);
            if (n.path_sample.has_value()) {
                out += ", \"path_sample\": {\"distance\": " + fmt_num(n.path_sample->distance_px) +
                       ", \"x\": " + fmt_num(n.path_sample->world_point.x) +
                       ", \"y\": " + fmt_num(n.path_sample->world_point.y) +
                       ", \"tangent_deg\": " + fmt_num(n.path_sample->world_tangent_deg) + "}";
            }
            if (n.line_advance_px.has_value()) {
                out += ", \"line_advance_px\": " + fmt_num(*n.line_advance_px);
            }
            if (n.text_path_length.has_value()) {
                out += ", \"path_length\": " + fmt_num(*n.text_path_length) +
                       ", \"path_overflow\": {\"mode\": " +
                       escape_json(n.text_path_overflow_mode.value_or("clip")) +
                       ", \"clipped\": " +
                       (n.text_path_clipped.value_or(false) ? "true" : "false") + "}";
            }
        }
        out += "}";
        if (i + 1 < nodes.size()) out += ",";
        out += "\n";
    }
    out += nodes.empty() ? "]" : "  ]";

    if (opts.include_anchors) {
        out += ",\n  \"anchors\": [";
        if (!anchors.empty()) out += "\n";
        for (size_t i = 0; i < anchors.size(); ++i) {
            const auto& a = anchors[i];
            out += "    {\"node\": " + escape_json(a.node_id) +
                   ", \"anchor\": " + escape_json(a.anchor_name) +
                   ", \"x\": " + fmt_num(a.world_pos.x) +
                   ", \"y\": " + fmt_num(a.world_pos.y) + "}";
            if (i + 1 < anchors.size()) out += ",";
            out += "\n";
        }
        out += anchors.empty() ? "]\n" : "  ]\n";
    } else {
        out += "\n";
    }

    out += "}\n";
    return out;
}

} // namespace

namespace {

const char* param_type_name(ir::ParamType t) noexcept {
    switch (t) {
        case ir::ParamType::Length: return "Length";
        case ir::ParamType::Number: return "Number";
        case ir::ParamType::String: return "String";
        case ir::ParamType::Color: return "Color";
        case ir::ParamType::Bool: return "Bool";
        case ir::ParamType::Palette: return "Palette";
        case ir::ParamType::Font: return "Font";
        case ir::ParamType::Style: return "Style";
        case ir::ParamType::Brush: return "Brush";
    }
    return "String";
}

const char* graphic_kind_name(ir::GraphicKind k) noexcept {
    switch (k) {
        case ir::GraphicKind::Scene: return "scene";
        case ir::GraphicKind::Template: return "template";
        case ir::GraphicKind::Component: return "component";
    }
    return "scene";
}

struct ParamInfo {
    std::string name;
    std::string type;
    bool required = false;
    std::optional<std::string> default_value;
};

struct EntryInfo {
    std::string name;
    std::string ref;
    std::string kind;
    std::optional<double> artboard_w;
    std::optional<double> artboard_h;
    bool artboard_clip = false;
    double duration_sec = 0.0;
    bool loop = false;
    size_t node_count = 0;
    std::vector<ParamInfo> params;
};

std::vector<std::string> collect_dep_aliases(const ir::ProjectIR& proj) {
    std::vector<std::string> aliases;
    aliases.reserve(proj.manifest.deps.size());
    for (const auto& d : proj.manifest.deps) {
        aliases.push_back(d.key);
    }
    return aliases;
}

const ir::ProjectIR* find_dep_project(
    const ir::ProjectIR& owner, const std::string& alias,
    std::unordered_map<std::string, ir::ProjectIR>& dep_cache, const pkg::Lockfile& lockfile) {
    auto it = dep_cache.find(alias);
    if (it != dep_cache.end()) return &it->second;
    for (const auto& d : owner.manifest.deps) {
        if (d.key != alias) continue;
        pkg::PackageOptions popts;
        popts.offline = true;
        auto ddir =
            pkg::resolve_dependency_dir(owner.root_dir, d.key, d.value, lockfile, popts, d.span);
        if (!ddir.ok()) return nullptr;
        auto dproj = loader::load_project(ddir.value());
        if (!dproj.ok()) return nullptr;
        auto [ins, _] = dep_cache.emplace(alias, dproj.take_value());
        return &ins->second;
    }
    return nullptr;
}

std::optional<std::pair<const ir::ProjectIR*, const ir::GraphicIR*>> resolve_graphic_for_info(
    const ir::ProjectIR& owner, const std::string& current_canonical_id,
    std::string_view ref_text, const SourceSpan& span,
    std::unordered_map<std::string, ir::ProjectIR>& dep_cache, const pkg::Lockfile& lockfile) {
    if (ref_text.starts_with("@")) {
        auto parsed = pkg::parse_at_ref(ref_text, collect_dep_aliases(owner), span);
        if (!parsed.ok() || parsed.value().kind != pkg::RefKind::Graphic) {
            return std::nullopt;
        }
        const auto& pr = parsed.value();
        const ir::ProjectIR* target_proj =
            pr.package_alias.empty() ? &owner
                                     : find_dep_project(owner, pr.package_alias, dep_cache, lockfile);
        if (!target_proj) return std::nullopt;
        const ir::GraphicIR* g = target_proj->find_graphic(pr.resource_id);
        if (!g) return std::nullopt;
        return std::make_pair(target_proj, g);
    }

    if (ref_text.starts_with("./") || ref_text.starts_with("../")) {
        auto rel = pkg::resolve_relative_graphic(current_canonical_id, ref_text, span);
        if (!rel.ok()) return std::nullopt;
        const ir::GraphicIR* g = owner.find_graphic(rel.value());
        if (!g) return std::nullopt;
        return std::make_pair(&owner, g);
    }

    const ir::GraphicIR* g = owner.find_graphic(ref_text);
    if (!g) return std::nullopt;
    return std::make_pair(&owner, g);
}

std::optional<std::string> resolve_palette_id_for_info(
    const ir::ProjectIR& project, std::string_view ref_text,
    std::unordered_map<std::string, ir::ProjectIR>& dep_cache, const pkg::Lockfile& lockfile) {
    if (ref_text.empty()) return std::nullopt;
    if (ref_text.starts_with("@")) {
        auto parsed =
            pkg::parse_at_ref(ref_text, collect_dep_aliases(project), project.manifest.span);
        if (!parsed.ok() || parsed.value().kind != pkg::RefKind::Palette) {
            return std::nullopt;
        }
        const auto& pr = parsed.value();
        const ir::ProjectIR* target_proj =
            pr.package_alias.empty()
                ? &project
                : find_dep_project(project, pr.package_alias, dep_cache, lockfile);
        if (!target_proj) return std::nullopt;
        const ir::PaletteIR* pal = target_proj->find_palette(pr.resource_id);
        if (!pal) return std::nullopt;
        return pal->id;
    }
    const ir::PaletteIR* pal = project.find_palette(ref_text);
    if (!pal) return std::nullopt;
    return pal->id;
}

std::optional<double> eval_info_length(const ir::LengthProp& prop, const expr::ExprContext& ctx) {
    if (const double* lit = prop.as_literal()) {
        return *lit;
    }
    if (const auto* ex = prop.as_expr()) {
        auto res = expr::eval_length_px(ex->text, ex->span, ctx);
        if (res.ok()) {
            return res.value();
        }
    }
    return std::nullopt;
}

std::string format_info_toon(const ir::ProjectIR& project,
                             const std::optional<std::string>& active_palette,
                             const std::vector<EntryInfo>& entries) {
    std::string out;
    out += "project:\n";
    out += "  name: " + quote_toon_cell(project.manifest.name) + "\n";
    out += "  version: " +
           (project.manifest.version.empty() ? "null" : quote_toon_cell(project.manifest.version)) +
           "\n";
    out += "  dpi: " + fmt_num(project.manifest.defaults.dpi) + "\n";
    out += "  active_palette: " +
           (active_palette.has_value() ? quote_toon_cell(*active_palette) : "null") + "\n";
    out += "  palettes: [";
    for (size_t i = 0; i < project.palettes.size(); ++i) {
        if (i > 0) out += ", ";
        out += quote_toon_cell(project.palettes[i].id);
    }
    out += "]\n";

    if (entries.empty()) {
        out += "entries: []\n";
        return out;
    }

    out += "entries:\n";
    for (const auto& e : entries) {
        out += "  - name: " + quote_toon_cell(e.name) + "\n";
        out += "    ref: " + quote_toon_cell(e.ref) + "\n";
        out += "    kind: " + e.kind + "\n";
        out += "    artboard:\n";
        out += "      width: " + (e.artboard_w.has_value() ? fmt_num(*e.artboard_w) : "null") + "\n";
        out += "      height: " + (e.artboard_h.has_value() ? fmt_num(*e.artboard_h) : "null") +
               "\n";
        out += "      clip: " + std::string(e.artboard_clip ? "true" : "false") + "\n";
        out += "    timeline:\n";
        out += "      duration: " + fmt_num(e.duration_sec) + "\n";
        out += "      loop: " + std::string(e.loop ? "true" : "false") + "\n";
        out += "    node_count: " + std::to_string(e.node_count) + "\n";
        out += "    params[" + std::to_string(e.params.size()) + "]{name,type,required,default}:\n";
        for (const auto& p : e.params) {
            out += "      " + quote_toon_cell(p.name) + "," + p.type + "," +
                   (p.required ? "true" : "false") + "," +
                   (p.default_value.has_value() ? quote_toon_cell(*p.default_value) : "null") +
                   "\n";
        }
    }
    return out;
}

std::string format_info_json(const ir::ProjectIR& project,
                             const std::optional<std::string>& active_palette,
                             const std::vector<EntryInfo>& entries) {
    std::string out;
    out += "{\n";
    out += "  \"project\": {\n";
    out += "    \"name\": " + escape_json(project.manifest.name) + ",\n";
    out += "    \"version\": " +
           (project.manifest.version.empty() ? "null" : escape_json(project.manifest.version)) +
           ",\n";
    out += "    \"dpi\": " + fmt_num(project.manifest.defaults.dpi) + ",\n";
    out += "    \"active_palette\": " +
           (active_palette.has_value() ? escape_json(*active_palette) : "null") + ",\n";
    out += "    \"palettes\": [";
    for (size_t i = 0; i < project.palettes.size(); ++i) {
        if (i > 0) out += ", ";
        out += escape_json(project.palettes[i].id);
    }
    out += "]\n";
    out += "  },\n";

    out += "  \"entries\": [";
    if (!entries.empty()) out += "\n";
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        out += "    {\n";
        out += "      \"name\": " + escape_json(e.name) + ",\n";
        out += "      \"ref\": " + escape_json(e.ref) + ",\n";
        out += "      \"kind\": " + escape_json(e.kind) + ",\n";
        out += "      \"artboard\": {\"width\": " +
               (e.artboard_w.has_value() ? fmt_num(*e.artboard_w) : "null") + ", \"height\": " +
               (e.artboard_h.has_value() ? fmt_num(*e.artboard_h) : "null") +
               ", \"clip\": " + std::string(e.artboard_clip ? "true" : "false") + "},\n";
        out += "      \"timeline\": {\"duration\": " + fmt_num(e.duration_sec) +
               ", \"loop\": " + std::string(e.loop ? "true" : "false") + "},\n";
        out += "      \"node_count\": " + std::to_string(e.node_count) + ",\n";
        out += "      \"params\": [";
        if (!e.params.empty()) out += "\n";
        for (size_t pi = 0; pi < e.params.size(); ++pi) {
            const auto& p = e.params[pi];
            out += "        {\"name\": " + escape_json(p.name) +
                   ", \"type\": " + escape_json(p.type) +
                   ", \"required\": " + std::string(p.required ? "true" : "false") +
                   ", \"default\": " +
                   (p.default_value.has_value() ? escape_json(*p.default_value) : "null") + "}";
            if (pi + 1 < e.params.size()) out += ",";
            out += "\n";
        }
        out += e.params.empty() ? "]\n" : "      ]\n";
        out += "    }";
        if (i + 1 < entries.size()) out += ",";
        out += "\n";
    }
    out += entries.empty() ? "]\n" : "  ]\n";
    out += "}\n";
    return out;
}

} // namespace

Result<std::string> inspect_project_info(const ir::ProjectIR& project, const InfoOptions& options) {
    pkg::Lockfile lockfile;
    auto lock_res = pkg::load_lockfile(project.root_dir / "codlustrator.lock");
    if (lock_res.ok()) {
        lockfile = lock_res.take_value();
    }
    std::unordered_map<std::string, ir::ProjectIR> dep_cache;

    std::optional<std::string> active_palette;
    if (options.palette_override.has_value() && !options.palette_override->empty()) {
        active_palette =
            resolve_palette_id_for_info(project, *options.palette_override, dep_cache, lockfile);
        if (!active_palette.has_value()) {
            return Result<std::string>::err("E210",
                                            "unknown palette '" + *options.palette_override + "'",
                                            project.manifest.span);
        }
    } else if (!project.manifest.defaults.palette.empty()) {
        active_palette = resolve_palette_id_for_info(project, project.manifest.defaults.palette,
                                                     dep_cache, lockfile);
    }

    struct TargetEntry {
        std::string name;
        std::string ref;
    };
    std::vector<TargetEntry> targets;
    if (options.entry.empty()) {
        for (const auto& e : project.manifest.entries) {
            targets.push_back(TargetEntry{e.key, e.value});
        }
    } else {
        bool found = false;
        for (const auto& e : project.manifest.entries) {
            if (e.key == options.entry) {
                targets.push_back(TargetEntry{e.key, e.value});
                found = true;
                break;
            }
        }
        if (!found) {
            auto g = resolve_graphic_for_info(project, "", options.entry, project.manifest.span,
                                              dep_cache, lockfile);
            if (!g.has_value()) {
                return Result<std::string>::err("E400", "unknown entry '" + options.entry + "'",
                                                project.manifest.span);
            }
            targets.push_back(TargetEntry{options.entry, options.entry});
        }
    }

    std::vector<EntryInfo> entries;
    entries.reserve(targets.size());
    for (const auto& t : targets) {
        auto resolved =
            resolve_graphic_for_info(project, "", t.ref, project.manifest.span, dep_cache, lockfile);
        if (!resolved.has_value()) {
            return Result<std::string>::err(
                "E400", "entry '" + t.name + "' references unknown graphic '" + t.ref + "'",
                project.manifest.span);
        }

        const ir::ProjectIR* target_proj = resolved->first;
        const ir::GraphicIR* target_g = resolved->second;
        const ir::GraphicIR* render_g = target_g;

        if (target_g->use_ref.has_value()) {
            if (auto tpl = resolve_graphic_for_info(*target_proj, target_g->canonical_id,
                                                    *target_g->use_ref, target_g->use_span,
                                                    dep_cache, lockfile)) {
                render_g = tpl->second;
            }
        }

        EntryInfo ei;
        ei.name = t.name;
        ei.ref = t.ref;
        ei.kind = graphic_kind_name(target_g->kind);
        ei.node_count = render_g->nodes.size();

        // Gather params (scene params first, then template params resolved with `with:`).
        std::unordered_map<std::string, std::string> with_bindings;
        for (const auto& b : target_g->with) {
            with_bindings[b.name] = b.value.text;
        }
        std::unordered_set<std::string> seen_params;
        for (const auto& p : target_g->params) {
            if (!seen_params.insert(p.name).second) continue;
            ParamInfo pi;
            pi.name = p.name;
            pi.type = param_type_name(p.type);
            if (p.default_value.has_value()) {
                pi.required = false;
                pi.default_value = p.default_value->text;
            } else {
                pi.required = true;
            }
            ei.params.push_back(std::move(pi));
        }
        if (render_g != target_g) {
            for (const auto& p : render_g->params) {
                if (!seen_params.insert(p.name).second) continue;
                ParamInfo pi;
                pi.name = p.name;
                pi.type = param_type_name(p.type);
                auto wit = with_bindings.find(p.name);
                if (wit != with_bindings.end()) {
                    pi.required = false;
                    pi.default_value = wit->second;
                } else if (p.default_value.has_value()) {
                    pi.required = false;
                    pi.default_value = p.default_value->text;
                } else {
                    pi.required = true;
                }
                ei.params.push_back(std::move(pi));
            }
        }

        // Evaluate artboard/bounds dimensions best-effort using known default/with values.
        std::unordered_map<std::string, expr::ExprValue> param_values;
        expr::ExprContext base_ctx;
        base_ctx.dpi = project.manifest.defaults.dpi;
        base_ctx.allow_percent = false;
        for (const auto& p : ei.params) {
            if (!p.default_value.has_value()) continue;
            if (p.type == "Length" || p.type == "Number") {
                auto ev = expr::eval_expression(*p.default_value, {}, base_ctx);
                if (ev.ok()) {
                    param_values[p.name] = ev.value();
                }
            }
        }
        expr::ExprContext ab_ctx = base_ctx;
        ab_ctx.lookup_var = [&](std::string_view name) -> std::optional<expr::ExprValue> {
            auto it = param_values.find(std::string(name));
            if (it != param_values.end()) return it->second;
            return std::nullopt;
        };

        if (render_g->artboard.has_value()) {
            const auto& ab = *render_g->artboard;
            ei.artboard_clip = ab.clip;
            ei.artboard_w = eval_info_length(ab.width, ab_ctx);
            ei.artboard_h = eval_info_length(ab.height, ab_ctx);
        } else if (render_g->bounds.has_value() && !render_g->bounds->is_auto) {
            const auto& b = *render_g->bounds;
            ei.artboard_w = eval_info_length(b.width, ab_ctx);
            ei.artboard_h = eval_info_length(b.height, ab_ctx);
        }

        // Timeline metadata (mirrors SceneEvaluator::apply_timeline).
        auto apply_tl = [&](const std::optional<ir::TimelineIR>& tl) {
            if (!tl.has_value()) return;
            ei.duration_sec = std::max(ei.duration_sec, tl->duration_sec);
            ei.loop = tl->loop;
        };
        apply_tl(render_g->timeline);
        if (target_g != render_g) {
            apply_tl(target_g->timeline);
        }

        entries.push_back(std::move(ei));
    }

    if (options.format == InspectFormat::Json) {
        return Result<std::string>::ok(format_info_json(project, active_palette, entries));
    }
    return Result<std::string>::ok(format_info_toon(project, active_palette, entries));
}

std::string inspect_scene(const eval::EvaluatedScene& scene, const InspectOptions& options) {
    std::vector<FlatNode> flat_nodes;
    std::vector<FlatAnchor> flat_anchors;
    size_t anon_counter = 0;
    flatten_nodes(scene.nodes, "", 1, options, flat_nodes, flat_anchors, anon_counter);

    if (options.format == InspectFormat::Json) {
        return format_json(scene, flat_nodes, flat_anchors, options);
    }
    return format_toon(scene, flat_nodes, flat_anchors, options);
}

struct TextOverflowSample {
    std::string qualified_id;
    double required_height = 0.0;
    double max_height = 0.0;
};

void collect_text_overflows(const std::vector<eval::EvaluatedNode>& nodes,
                            const std::string& prefix, size_t& anon_counter,
                            std::vector<TextOverflowSample>& out) {
    for (const auto& n : nodes) {
        const std::string local_id =
            n.id.empty() ? ("_anon_" + std::to_string(anon_counter++)) : n.id;
        const std::string qualified_id = prefix.empty() ? local_id : (prefix + "." + local_id);

        if (!n.visible || n.opacity <= 0.0) {
            continue;
        }

        if (const auto* txt = std::get_if<eval::EvaluatedText>(&n.payload)) {
            if (!txt->on_path && txt->max_height > 0.0 &&
                txt->measured_height > txt->max_height + 0.5) {
                out.push_back(TextOverflowSample{qualified_id, txt->measured_height,
                                                 txt->max_height});
            }
        }
        if (const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload)) {
            collect_text_overflows(grp->children, qualified_id, anon_counter, out);
        }
    }
}

void emit_text_overflow_diagnostics(const eval::EvaluatedScene& scene, Diagnostics& diags,
                                    bool strict) {
    size_t anon_counter = 0;
    std::vector<TextOverflowSample> overflows;
    collect_text_overflows(scene.nodes, "", anon_counter, overflows);
    for (const auto& o : overflows) {
        std::string msg = "text node '" + o.qualified_id + "' overflows max_height (required " +
                          fmt_num(o.required_height) + "px > max_height " + fmt_num(o.max_height) +
                          "px)";
        if (strict) {
            diags.add_error("E412", std::move(msg), {});
        } else {
            diags.add_warning("W412", std::move(msg), {});
        }
    }
}

namespace {

bool is_ignorable_glyph_codepoint(uint32_t cp) noexcept {
    return cp <= 0x20u || cp == 0x7Fu || cp == 0x00A0u || (cp >= 0x2000u && cp <= 0x200Fu) ||
           cp == 0x2028u || cp == 0x2029u || cp == 0x202Fu || cp == 0x205Fu || cp == 0x3000u ||
           cp == 0xFEFFu;
}

bool decode_utf8_next(std::string_view s, size_t& pos, uint32_t& out_cp,
                      std::string_view& out_slice) noexcept {
    if (pos >= s.size()) return false;
    const size_t start = pos;
    const unsigned char b0 = static_cast<unsigned char>(s[pos]);
    if ((b0 & 0x80u) == 0u) {
        out_cp = b0;
        pos += 1;
    } else if ((b0 & 0xE0u) == 0xC0u && pos + 1 < s.size()) {
        out_cp = ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6) |
                 static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 1]) & 0x3Fu);
        pos += 2;
    } else if ((b0 & 0xF0u) == 0xE0u && pos + 2 < s.size()) {
        out_cp = ((static_cast<uint32_t>(b0 & 0x0Fu)) << 12) |
                 ((static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 1]) & 0x3Fu)) << 6) |
                 static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 2]) & 0x3Fu);
        pos += 3;
    } else if ((b0 & 0xF8u) == 0xF0u && pos + 3 < s.size()) {
        out_cp = ((static_cast<uint32_t>(b0 & 0x07u)) << 18) |
                 ((static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 1]) & 0x3Fu)) << 12) |
                 ((static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 2]) & 0x3Fu)) << 6) |
                 static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 3]) & 0x3Fu);
        pos += 4;
    } else {
        out_cp = 0xFFFDu;
        pos += 1;
    }
    out_slice = s.substr(start, pos - start);
    return true;
}

std::string format_codepoint_hex(uint32_t cp) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "U+%04X", cp);
    return std::string(buf);
}

void collect_missing_glyphs(
    const std::vector<eval::EvaluatedNode>& nodes, const std::string& prefix, size_t& anon_counter,
    std::unordered_map<std::string, std::optional<fonts::SfntCmap>>& cmap_cache, Diagnostics& diags,
    bool strict) {
    for (const auto& n : nodes) {
        const std::string local_id =
            n.id.empty() ? ("_anon_" + std::to_string(anon_counter++)) : n.id;
        const std::string qualified_id = prefix.empty() ? local_id : (prefix + "." + local_id);

        if (const auto* txt = std::get_if<eval::EvaluatedText>(&n.payload)) {
            if (!txt->font_path.empty() && !txt->content.empty()) {
                const std::string key = txt->font_path.string();
                auto it = cmap_cache.find(key);
                if (it == cmap_cache.end()) {
                    it = cmap_cache.emplace(key, fonts::read_sfnt_cmap(txt->font_path)).first;
                }
                if (it->second.has_value()) {
                    const auto& cmap = *it->second;
                    std::unordered_set<uint32_t> reported;
                    size_t pos = 0;
                    uint32_t cp = 0;
                    std::string_view slice;
                    const std::string font_label =
                        txt->font_ref.empty() ? txt->font_path.filename().string() : txt->font_ref;
                    while (decode_utf8_next(txt->content, pos, cp, slice)) {
                        if (is_ignorable_glyph_codepoint(cp)) continue;
                        if (cmap.has_codepoint(cp)) continue;
                        if (!reported.insert(cp).second) continue;
                        std::string msg = "text node '" + qualified_id + "' contains character '" +
                                          std::string(slice) + "' (" + format_codepoint_hex(cp) +
                                          ") not present in font '" + font_label + "'";
                        if (strict) {
                            diags.add_error("E311", std::move(msg), txt->source_span);
                        } else {
                            diags.add_warning("W311", std::move(msg), txt->source_span);
                        }
                    }
                }
            }
        }
        if (const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload)) {
            collect_missing_glyphs(grp->children, qualified_id, anon_counter, cmap_cache, diags,
                                   strict);
        }
    }
}

} // namespace

void check_scene_glyphs(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict) {
    size_t anon_counter = 0;
    std::unordered_map<std::string, std::optional<fonts::SfntCmap>> cmap_cache;
    collect_missing_glyphs(scene.nodes, "", anon_counter, cmap_cache, diags, strict);
}

void check_scene_bounds(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict) {
    check_scene_glyphs(scene, diags, strict);
    emit_text_overflow_diagnostics(scene, diags, strict);
    if (scene.artboard_clip) return;
    size_t anon_counter = 0;
    std::vector<BoundsSample> samples;
    collect_checked_bounds(scene.nodes, "", scene.artboard_w, scene.artboard_h, false,
                           anon_counter, samples);
    for (const auto& s : samples) {
        if (!s.outside) continue;
        const auto& b = s.bounds;
        const double x2 = b.x + b.w;
        const double y2 = b.y + b.h;
        std::string msg = "node '" + s.qualified_id + "' bounds [" + fmt_num(b.x) + ", " +
                          fmt_num(b.y) + ", " + fmt_num(x2) + ", " + fmt_num(y2) +
                          "] extend outside artboard [0, 0, " + fmt_num(scene.artboard_w) + ", " +
                          fmt_num(scene.artboard_h) + "]";
        if (strict) {
            diags.add_error("E410", std::move(msg), {});
        } else {
            diags.add_warning("W410", std::move(msg), {});
        }
    }
}

void check_project_bounds(const ir::ProjectIR& project, const eval::EvalOptions& base_eval_opts,
                          const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict) {
    check_scene_glyphs(scene, diags, strict);
    emit_text_overflow_diagnostics(scene, diags, strict);
    if (scene.artboard_clip) return;
    size_t anon_counter = 0;
    std::vector<BoundsSample> samples;
    collect_checked_bounds(scene.nodes, "", scene.artboard_w, scene.artboard_h, false,
                           anon_counter, samples);

    std::vector<const BoundsSample*> oob;
    std::unordered_map<std::string, const BoundsSample*> base_by_id;
    std::unordered_set<std::string> oob_ids;
    base_by_id.reserve(samples.size());
    for (const auto& s : samples) {
        base_by_id[s.qualified_id] = &s;
        if (s.outside) {
            oob.push_back(&s);
            oob_ids.insert(s.qualified_id);
        }
    }
    const bool has_animated_spatial =
        scene.duration_sec > 0.0 && !scene.animated_spatial_nodes.empty();
    if (oob.empty() && !has_animated_spatial) return;

    struct ExitRecord {
        std::vector<double> timestamps;
        double first_t = 0.0;
        eval::WorldBounds first_bounds;
    };

    std::unordered_set<std::string> enters_view;
    std::unordered_set<std::string> moves_over_time;
    std::unordered_map<std::string, ExitRecord> exits_view;
    std::vector<std::string> exit_order;
    if (has_animated_spatial) {
        const std::array<double, 5> fracs = {0.0, 0.25, 0.5, 0.75, 1.0};
        for (double frac : fracs) {
            const double t = scene.duration_sec * frac;
            if (std::fabs(t - scene.time_sec) < 1e-6) continue;
            eval::EvalOptions opts = base_eval_opts;
            opts.time_sec = t;
            auto ev = eval::evaluate_project(project, opts);
            if (!ev.ok()) continue;

            size_t tmp_anon = 0;
            std::vector<BoundsSample> frame_samples;
            collect_checked_bounds(ev.value().nodes, "", ev.value().artboard_w,
                                   ev.value().artboard_h, false, tmp_anon, frame_samples);
            std::unordered_map<std::string, const BoundsSample*> by_id;
            by_id.reserve(frame_samples.size());
            for (const auto& fs : frame_samples) {
                by_id[fs.qualified_id] = &fs;
            }
            for (const BoundsSample* item : oob) {
                auto it = by_id.find(item->qualified_id);
                if (it == by_id.end()) continue;
                const auto& fb = it->second->bounds;
                const auto& ob = item->bounds;
                const bool moved = std::fabs(fb.x - ob.x) > 0.5 || std::fabs(fb.y - ob.y) > 0.5 ||
                                   std::fabs(fb.w - ob.w) > 0.5 || std::fabs(fb.h - ob.h) > 0.5;
                if (moved) {
                    moves_over_time.insert(item->qualified_id);
                    if (!it->second->outside) {
                        enters_view.insert(item->qualified_id);
                    }
                }
            }
            for (const auto& fs : frame_samples) {
                if (!fs.outside || oob_ids.count(fs.qualified_id) > 0) continue;
                bool is_animated =
                    id_matches_animated_spatial(fs.qualified_id, scene.animated_spatial_nodes);
                if (!is_animated) {
                    auto bit = base_by_id.find(fs.qualified_id);
                    if (bit != base_by_id.end()) {
                        const auto& fb = fs.bounds;
                        const auto& bb = bit->second->bounds;
                        is_animated = std::fabs(fb.x - bb.x) > 0.5 ||
                                      std::fabs(fb.y - bb.y) > 0.5 ||
                                      std::fabs(fb.w - bb.w) > 0.5 ||
                                      std::fabs(fb.h - bb.h) > 0.5;
                    }
                }
                if (!is_animated) continue;
                auto [it, inserted] = exits_view.emplace(fs.qualified_id, ExitRecord{});
                if (inserted) {
                    exit_order.push_back(fs.qualified_id);
                    it->second.first_t = t;
                    it->second.first_bounds = fs.bounds;
                }
                it->second.timestamps.push_back(t);
            }
        }
    }

    for (const BoundsSample* item : oob) {
        if (enters_view.count(item->qualified_id) > 0) {
            diags.add_note("N410",
                           "node '" + item->qualified_id + "' is outside artboard at t=" +
                               fmt_num(scene.time_sec) +
                               "s but enters artboard bounds during timeline (animated)",
                           {});
            continue;
        }
        const auto& b = item->bounds;
        const double x2 = b.x + b.w;
        const double y2 = b.y + b.h;
        std::string msg = "node '" + item->qualified_id + "' bounds [" + fmt_num(b.x) + ", " +
                          fmt_num(b.y) + ", " + fmt_num(x2) + ", " + fmt_num(y2) +
                          "] extend outside artboard [0, 0, " + fmt_num(scene.artboard_w) + ", " +
                          fmt_num(scene.artboard_h) + "]";
        if (moves_over_time.count(item->qualified_id) > 0 ||
            id_matches_animated_spatial(item->qualified_id, scene.animated_spatial_nodes)) {
            msg += " (animated, but remains outside artboard across timeline)";
        }
        if (strict) {
            diags.add_error("E410", std::move(msg), {});
        } else {
            diags.add_warning("W410", std::move(msg), {});
        }
    }

    for (const std::string& qid : exit_order) {
        const auto& rec = exits_view.at(qid);
        std::string ts_list;
        for (size_t i = 0; i < rec.timestamps.size(); ++i) {
            if (i > 0) ts_list += ", ";
            ts_list += fmt_num(rec.timestamps[i]) + "s";
        }
        const auto& b = rec.first_bounds;
        std::string msg = "node '" + qid + "' exits artboard [0, 0, " +
                          fmt_num(scene.artboard_w) + ", " + fmt_num(scene.artboard_h) +
                          "] at t=" + ts_list + " (at t=" + fmt_num(rec.first_t) + "s bounds [" +
                          fmt_num(b.x) + ", " + fmt_num(b.y) + ", " + fmt_num(b.x + b.w) + ", " +
                          fmt_num(b.y + b.h) + "])";
        if (strict) {
            diags.add_error("E410", std::move(msg), {});
        } else {
            diags.add_warning("W410", std::move(msg), {});
        }
    }
}

} // namespace codlustrator::inspect
