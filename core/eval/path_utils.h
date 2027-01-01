#pragma once

#include "eval/evaluated_scene.h"
#include "eval/math2d.h"
#include "ir/node.h"
#include "ir/resources.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace codlustrator::eval {

// Parses SVG path `d` strings (M/L/H/V/C/S/Q/T/A/Z, absolute & relative) into normalized
// cubic Bezier commands (M/L/C/Z). Elliptical arcs (A/a) are converted via W3C SVG 1.1 F.6.5/F.6.6.
std::vector<EvaluatedPathCommand> parse_svg_path_d(std::string_view d);

// Strict variant that populates `out_error` when `d` is empty, contains unrecognized commands,
// or is missing numeric arguments.
std::vector<EvaluatedPathCommand> parse_svg_path_d_checked(std::string_view d,
                                                           std::string& out_error);

struct EvaluatedSplinePoint {
    Vec2 pos{};
    std::optional<Vec2> in_rel;  // Relative incoming handle offset from pos.
    std::optional<Vec2> out_rel; // Relative outgoing handle offset from pos.
};

// Builds normalized M/L/C/Z commands from parametric points using centripetal Catmull-Rom
// (alpha = 0.5) for `smooth` mode or straight segments for `polyline` mode.
std::vector<EvaluatedPathCommand>
build_spline_path_commands(const std::vector<EvaluatedSplinePoint>& points,
                           ir::PathCurveMode curve_mode, bool closed);

// Reverses normalized M/L/C/Z commands cleanly subpath by subpath.
std::vector<EvaluatedPathCommand>
reverse_path_commands(const std::vector<EvaluatedPathCommand>& cmds);

// Slices normalized M/L/C/Z commands to arc-length range [s0, s1] using exact De Casteljau
// subdivision on boundary segments.
std::vector<EvaluatedPathCommand>
slice_path_commands(const std::vector<EvaluatedPathCommand>& cmds, double s0, double s1);

// Stitches multiple path command lists into one continuous watertight contour.
std::vector<EvaluatedPathCommand>
stitch_path_segments(const std::vector<std::vector<EvaluatedPathCommand>>& segments, bool closed);

// Applies a 2D affine matrix to normalized M/L/C/Z commands.
std::vector<EvaluatedPathCommand>
transform_path_commands(const std::vector<EvaluatedPathCommand>& cmds, const Matrix3x3& m);

// Converts evaluated vector primitives to normalized M/L/C/Z cubic Bezier commands.
std::vector<EvaluatedPathCommand> rect_to_path_commands(const EvaluatedRect& r);
std::vector<EvaluatedPathCommand> circle_to_path_commands(const EvaluatedCircle& c);
std::vector<EvaluatedPathCommand> ellipse_to_path_commands(const EvaluatedEllipse& e);
std::vector<EvaluatedPathCommand> line_to_path_commands(const EvaluatedLine& l);
std::vector<EvaluatedPathCommand> polygon_to_path_commands(const EvaluatedPolygon& p);

// Computes tight control-point bounding box of normalized path commands.
WorldBounds compute_path_commands_bounds(const std::vector<EvaluatedPathCommand>& cmds) noexcept;

// Serializes normalized M/L/C/Z commands to a compact SVG path `d` string.
std::string format_svg_path_d(const std::vector<EvaluatedPathCommand>& cmds);

struct PathSample {
    Vec2 pos{};
    Vec2 tangent{1.0, 0.0};
    double angle_deg = 0.0;
};

// Arc-length parameterized curve sampler over normalized M/L/C/Z commands.
class ArcLengthPath {
public:
    explicit ArcLengthPath(const std::vector<EvaluatedPathCommand>& cmds);

    double total_length() const noexcept { return total_length_; }
    bool is_closed() const noexcept { return closed_; }
    bool empty() const noexcept { return pts_.size() < 2 || total_length_ <= 1e-9; }

    PathSample sample(double s, ir::TextPathOverflow overflow, bool& out_visible) const noexcept;

private:
    std::vector<Vec2> pts_;
    std::vector<double> cum_len_;
    double total_length_ = 0.0;
    bool closed_ = false;
    Vec2 start_tangent_{1.0, 0.0};
    Vec2 end_tangent_{1.0, 0.0};
};

} // namespace codlustrator::eval
