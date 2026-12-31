#include "inspect/inspector.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace codelustrator::inspect {

namespace {

struct FlatNode {
    std::string id;
    std::string type_name;
    eval::WorldBounds bounds;
    double opacity = 1.0;
    bool visible = true;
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

void flatten_nodes(const std::vector<eval::EvaluatedNode>& nodes, std::vector<FlatNode>& out_nodes,
                   std::vector<FlatAnchor>& out_anchors, size_t& anon_counter) {
    for (const auto& n : nodes) {
        std::string id = n.id.empty() ? ("_anon_" + std::to_string(anon_counter++)) : n.id;
        out_nodes.push_back(FlatNode{id, n.type_name, n.world_bounds, n.opacity, n.visible});
        for (const auto& a : n.anchors) {
            out_anchors.push_back(FlatAnchor{id, a.name, a.world_pos});
        }
        if (const auto* g = std::get_if<eval::EvaluatedGroup>(&n.payload)) {
            flatten_nodes(g->children, out_nodes, out_anchors, anon_counter);
        }
    }
}

std::string format_toon(const eval::EvaluatedScene& scene, const std::vector<FlatNode>& nodes,
                        const std::vector<FlatAnchor>& anchors, bool include_anchors) {
    std::string out;
    out += "artboard:\n";
    out += "  width: " + fmt_num(scene.artboard_w) + "\n";
    out += "  height: " + fmt_num(scene.artboard_h) + "\n";
    out += "  dpi: " + fmt_num(scene.dpi) + "\n";
    out += "  time: " + fmt_num(scene.time_sec) + "\n";
    out += "  palette: " +
           (scene.active_palette_id.empty() ? "null" : quote_toon_cell(scene.active_palette_id)) +
           "\n";

    out += "nodes[" + std::to_string(nodes.size()) + "]{id,type,x,y,w,h,opacity,visible}:\n";
    for (const auto& n : nodes) {
        out += "  " + quote_toon_cell(n.id) + "," + n.type_name + "," + fmt_num(n.bounds.x) + "," +
               fmt_num(n.bounds.y) + "," + fmt_num(n.bounds.w) + "," + fmt_num(n.bounds.h) + "," +
               fmt_num(n.opacity) + "," + (n.visible ? "true" : "false") + "\n";
    }

    if (include_anchors) {
        out += "anchors[" + std::to_string(anchors.size()) + "]{node,anchor,x,y}:\n";
        for (const auto& a : anchors) {
            out += "  " + quote_toon_cell(a.node_id) + "," + quote_toon_cell(a.anchor_name) + "," +
                   fmt_num(a.world_pos.x) + "," + fmt_num(a.world_pos.y) + "\n";
        }
    }

    return out;
}

std::string format_json(const eval::EvaluatedScene& scene, const std::vector<FlatNode>& nodes,
                        const std::vector<FlatAnchor>& anchors, bool include_anchors) {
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
               ", \"visible\": " + (n.visible ? "true" : "false") + "}";
        if (i + 1 < nodes.size()) out += ",";
        out += "\n";
    }
    out += nodes.empty() ? "]" : "  ]";

    if (include_anchors) {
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
    flatten_nodes(scene.nodes, flat_nodes, flat_anchors, anon_counter);

    if (options.format == InspectFormat::Json) {
        return format_json(scene, flat_nodes, flat_anchors, options.include_anchors);
    }
    return format_toon(scene, flat_nodes, flat_anchors, options.include_anchors);
}

} // namespace codelustrator::inspect
