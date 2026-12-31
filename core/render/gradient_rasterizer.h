#pragma once

#include "eval/evaluated_scene.h"

#include <cstdint>
#include <vector>

namespace codlustrator::render {

struct RasterizedGradient {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint32_t> pixels; // premultiplied ABGR8888 (ThorVG ColorSpace::ABGR8888)
};

RasterizedGradient rasterize_freeform_gradient(const eval::EvaluatedFreeformGradient& grad,
                                               const eval::WorldBounds& local_bounds,
                                               double scale = 1.0);

RasterizedGradient rasterize_mesh_gradient(const eval::EvaluatedMeshGradient& grad,
                                           const eval::WorldBounds& local_bounds,
                                           double scale = 1.0);

} // namespace codlustrator::render
