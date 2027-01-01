#pragma once

#include "eval/evaluated_scene.h"
#include "render/renderer.h"

namespace tvg {
class Scene;
}

namespace codlustrator::render {

// Builds a ThorVG Scene in output pixel space (coordinates scaled by render_scale)
// containing vector debug overlays (grid lines, polymesh wireframes, anchor bboxes & crosshairs).
tvg::Scene* build_debug_overlay_scene(const eval::EvaluatedScene& scene,
                                      const DebugOverlayOptions& debug, double render_scale);

// Draws crisp, font-independent 5x7 bitmap labels (grid ruler ticks, mesh vertex IDs,
// and anchor/node labels) onto the rasterized ImageBuffer.
void draw_debug_overlay_labels(ImageBuffer& image, const eval::EvaluatedScene& scene,
                               const DebugOverlayOptions& debug, double render_scale);

} // namespace codlustrator::render
