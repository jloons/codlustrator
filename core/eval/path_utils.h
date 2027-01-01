#pragma once

#include "eval/evaluated_scene.h"
#include "eval/math2d.h"
#include "ir/resources.h"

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
