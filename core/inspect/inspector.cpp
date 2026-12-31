#include "inspect/inspector.h"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace codlustrator::inspect {

namespace {

struct FlatNode {
    std::string id;
    std::string type_name;
    eval::WorldBounds bounds;
    double opacity = 1.0;
    bool visible = true;
    double rotate_deg = 0.0;
    double scale_x = 1.0;
    double scale_y = 1.0;
    std::string fill_summary;
    std::string stroke_summary;
};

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
    bool needs_quote = sv.empty();
    for (char c : sv) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r' || c == ':' || c == '[') {
            needs_quote = true;
            break;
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
                   std::vector<FlatNode>& out_nodes, std::vector<FlatAnchor>& out_anchors,
                   size_t& anon_counter) {
    for (const auto& n : nodes) {
        const std::string local_id =
            n.id.empty() ? ("_anon_" + std::to_string(anon_counter++)) : n.id;
        const std::string qualified_id = prefix.empty() ? local_id : (prefix + "." + local_id);

        FlatNode fn;
        fn.id = qualified_id;
        fn.type_name = n.type_name;
        fn.bounds = n.world_bounds;
        fn.opacity = n.opacity;
        fn.visible = n.visible;
        decompose_local_transform(n.local_transform, fn.rotate_deg, fn.scale_x, fn.scale_y);
        extract_node_paints(n, fn.fill_summary, fn.stroke_summary);
        out_nodes.push_back(std::move(fn));

        for (const auto& a : n.anchors) {
            out_anchors.push_back(FlatAnchor{qualified_id, a.name, a.world_pos});
        }
        if (const auto* g = std::get_if<eval::EvaluatedGroup>(&n.payload)) {
            flatten_nodes(g->children, qualified_id, out_nodes, out_anchors, anon_counter);
        }
    }
}

void check_bounds_recursive(const std::vector<eval::EvaluatedNode>& nodes,
                            const std::string& prefix, double ab_w, double ab_h,
                            bool inside_clipped_ancestor, size_t& anon_counter, Diagnostics& diags,
                            bool strict) {
    constexpr double kEps = 0.5;
    for (const auto& n : nodes) {
        const std::string local_id =
            n.id.empty() ? ("_anon_" + std::to_string(anon_counter++)) : n.id;
        const std::string qualified_id = prefix.empty() ? local_id : (prefix + "." + local_id);

        if (!n.visible || n.opacity <= 0.0) {
            continue;
        }

        const auto* grp = std::get_if<eval::EvaluatedGroup>(&n.payload);
        const bool node_clips =
            (grp && grp->clip_to_bounds) || n.clip_node != nullptr || !n.clip_path_cmds.empty();

        // Check visible leaf nodes (or clipped container groups) when not already clipped by an ancestor.
        const bool should_check = !inside_clipped_ancestor && (!grp || node_clips);
        if (should_check && !n.world_bounds.empty()) {
            const auto& b = n.world_bounds;
            const double x2 = b.x + b.w;
            const double y2 = b.y + b.h;
            if (b.x < -kEps || b.y < -kEps || x2 > ab_w + kEps || y2 > ab_h + kEps) {
                const std::string msg = "node '" + qualified_id + "' bounds [" + fmt_num(b.x) +
                                        ", " + fmt_num(b.y) + ", " + fmt_num(x2) + ", " +
                                        fmt_num(y2) + "] extend outside artboard [0, 0, " +
                                        fmt_num(ab_w) + ", " + fmt_num(ab_h) + "]";
                if (strict) {
                    diags.add_error("E410", msg, {});
                } else {
                    diags.add_warning("W410", msg, {});
                }
            }
        }

        if (grp) {
            check_bounds_recursive(grp->children, qualified_id, ab_w, ab_h,
                                   inside_clipped_ancestor || node_clips, anon_counter, diags,
                                   strict);
        }
    }
}

std::string format_toon(const eval::EvaluatedScene& scene, const std::vector<FlatNode>& nodes,
                        const std::vector<FlatAnchor>& anchors, const InspectOptions& opts) {
    std::string out;
    out += "artboard:\n";
    out += "  width: " + fmt_num(scene.artboard_w) + "\n";
    out += "  height: " + fmt_num(scene.artboard_h) + "\n";
    out += "  dpi: " + fmt_num(scene.dpi) + "\n";
    out += "  time: " + fmt_num(scene.time_sec) + "\n";
    out += "  palette: " +
           (scene.active_palette_id.empty() ? "null" : quote_toon_cell(scene.active_palette_id)) +
           "\n";

    if (opts.include_details) {
        out += "nodes[" + std::to_string(nodes.size()) +
               "]{id,type,x,y,w,h,opacity,visible,rotate,scale_x,scale_y,fill,stroke}:\n";
        for (const auto& n : nodes) {
            out += "  " + quote_toon_cell(n.id) + "," + n.type_name + "," + fmt_num(n.bounds.x) +
                   "," + fmt_num(n.bounds.y) + "," + fmt_num(n.bounds.w) + "," +
                   fmt_num(n.bounds.h) + "," + fmt_num(n.opacity) + "," +
                   (n.visible ? "true" : "false") + "," + fmt_num(n.rotate_deg) + "," +
                   fmt_num(n.scale_x) + "," + fmt_num(n.scale_y) + "," +
                   quote_toon_cell(n.fill_summary) + "," + quote_toon_cell(n.stroke_summary) + "\n";
        }
    } else {
        out += "nodes[" + std::to_string(nodes.size()) + "]{id,type,x,y,w,h,opacity,visible}:\n";
        for (const auto& n : nodes) {
            out += "  " + quote_toon_cell(n.id) + "," + n.type_name + "," + fmt_num(n.bounds.x) +
                   "," + fmt_num(n.bounds.y) + "," + fmt_num(n.bounds.w) + "," +
                   fmt_num(n.bounds.h) + "," + fmt_num(n.opacity) + "," +
                   (n.visible ? "true" : "false") + "\n";
        }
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
        if (opts.include_details) {
            out += ", \"rotate\": " + fmt_num(n.rotate_deg) +
                   ", \"scale_x\": " + fmt_num(n.scale_x) +
                   ", \"scale_y\": " + fmt_num(n.scale_y) +
                   ", \"fill\": " + escape_json(n.fill_summary) +
                   ", \"stroke\": " + escape_json(n.stroke_summary);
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

std::string inspect_scene(const eval::EvaluatedScene& scene, const InspectOptions& options) {
    std::vector<FlatNode> flat_nodes;
    std::vector<FlatAnchor> flat_anchors;
    size_t anon_counter = 0;
    flatten_nodes(scene.nodes, "", flat_nodes, flat_anchors, anon_counter);

    if (options.format == InspectFormat::Json) {
        return format_json(scene, flat_nodes, flat_anchors, options);
    }
    return format_toon(scene, flat_nodes, flat_anchors, options);
}

void check_scene_bounds(const eval::EvaluatedScene& scene, Diagnostics& diags, bool strict) {
    size_t anon_counter = 0;
    check_bounds_recursive(scene.nodes, "", scene.artboard_w, scene.artboard_h, false,
                           anon_counter, diags, strict);
}

} // namespace codlustrator::inspect
