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

RasterizedGradient rasterize_halftone_fill(const eval::EvaluatedHalftoneFill& hf,
                                           const eval::WorldBounds& local_bounds,
                                           double scale = 1.0);

RasterizedGradient rasterize_hatch_fill(const eval::EvaluatedHatchFill& ht,
                                        const eval::WorldBounds& local_bounds,
                                        double scale = 1.0);

void apply_grain_to_buffer(std::vector<uint32_t>& pixels, uint32_t width, uint32_t height,
                           const eval::WorldBounds& box, const eval::EvaluatedGrain& grain);

} // namespace codlustrator::render
