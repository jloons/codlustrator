#pragma once

#include "eval/evaluated_scene.h"
#include "eval/math2d.h"
#include "eval/path_utils.h"
#include "ir/deform.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace codlustrator::eval {

struct EvaluatedSwayDeform {
    double amplitude = 0.0;
    ir::DeformAnchor anchor = ir::DeformAnchor::Start;
    ir::DeformAxis axis = ir::DeformAxis::X;
    double power = 2.0;
};

struct EvaluatedWaveDeform {
    double amplitude = 0.0;
    double frequency = 1.0;
    double phase_deg = 0.0;
    ir::DeformFade fade = ir::DeformFade::None;
    ir::DeformAxis axis = ir::DeformAxis::Y;
};

struct EvaluatedBendDeform {
    double angle_deg = 0.0;
    ir::DeformAxis axis = ir::DeformAxis::X;
    ir::DeformAnchor anchor = ir::DeformAnchor::Center;
};

struct EvaluatedBulgeDeform {
    double amount = 0.0;
    ir::DeformAxis axis = ir::DeformAxis::Y;
    double center = 0.5;
};

struct EvaluatedTaperDeform {
    double amount = 0.0;
    ir::DeformAxis axis = ir::DeformAxis::Y;
    ir::DeformAnchor anchor = ir::DeformAnchor::Start;
    std::optional<double> center;
};

struct EvaluatedTwistDeform {
    double angle_deg = 0.0;
    ir::DeformAxis axis = ir::DeformAxis::Y;
    ir::DeformAnchor anchor = ir::DeformAnchor::Center;
};

struct EvaluatedSkewDeform {
    double angle_deg = 0.0;
    ir::DeformAxis axis = ir::DeformAxis::X;
    ir::DeformAnchor anchor = ir::DeformAnchor::Start;
};

struct EvaluatedRoughenDeform {
    double amount = 0.0;
    double detail = 4.0;
    int seed = 0;
};

struct EvaluatedLatticeDeform {
    uint32_t rows = 2;
    uint32_t cols = 2;
    ir::DeformInterpolation interpolation = ir::DeformInterpolation::Smooth;
    std::vector<Vec2> points; // row-major rows * cols
};

struct EvaluatedPinControl {
    Vec2 rest{};
    Vec2 target{};
    double radius = 0.0; // <= 0 means global influence
    double weight = 1.0;
    double rotate_deg = 0.0;
};

struct EvaluatedPinsDeform {
    std::vector<EvaluatedPinControl> pins;
};

struct EvaluatedSpineDeform {
    std::shared_ptr<ArcLengthPath> guide;
    ir::DeformAxis rest_axis = ir::DeformAxis::Y;
    bool stretch = false;
};

struct EvaluatedDeform {
    using Variant =
        std::variant<EvaluatedSwayDeform, EvaluatedWaveDeform, EvaluatedBendDeform,
                     EvaluatedBulgeDeform, EvaluatedTaperDeform, EvaluatedTwistDeform,
                     EvaluatedSkewDeform, EvaluatedRoughenDeform, EvaluatedLatticeDeform,
                     EvaluatedPinsDeform, EvaluatedSpineDeform>;

    Variant value;
};

// Applies a single deformer to normalized M/L/C/Z commands with adaptive cubic subdivision.
// When `prefer_arc_param` is true and the path is a single open subpath, 1D deformers use
// exact arc-length parameterization along the curve; otherwise axis ratios in `ref_bounds` apply.
std::vector<EvaluatedPathCommand>
apply_deform_to_path(const std::vector<EvaluatedPathCommand>& cmds, const WorldBounds& ref_bounds,
                     const EvaluatedDeform& deform, bool prefer_arc_param = true,
                     double tolerance_px = 0.25);

// Applies an ordered sequence of deformers in node-local space.
std::vector<EvaluatedPathCommand>
apply_deforms_to_path(const std::vector<EvaluatedPathCommand>& cmds,
                      const std::vector<EvaluatedDeform>& deforms, bool prefer_arc_param = true,
                      double tolerance_px = 0.25);

// Evaluates a single deformer on a point in `ref_bounds` space (without arc-length param).
Vec2 eval_deform_point(Vec2 p, const WorldBounds& ref_bounds, const EvaluatedDeform& deform);

// Evaluates a deformer defined in an ancestor's coordinate space (`to_deform_space`) on a
// child-local point, mapping the deformed point back via `to_deform_space.inverse()`.
Vec2 apply_deform_to_point_in_space(Vec2 local_pt, const Matrix3x3& to_deform_space,
                                    const WorldBounds& deform_space_bounds,
                                    const EvaluatedDeform& deform);

// Applies a deformer defined in an ancestor's coordinate space (`to_deform_space`) to child-local
// commands, mapping deformed points back into child-local space via `to_deform_space.inverse()`.
std::vector<EvaluatedPathCommand>
apply_deform_to_path_in_space(const std::vector<EvaluatedPathCommand>& local_cmds,
                              const Matrix3x3& to_deform_space,
                              const WorldBounds& deform_space_bounds, const EvaluatedDeform& deform,
                              double tolerance_px = 0.25);

} // namespace codlustrator::eval
