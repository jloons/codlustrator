#pragma once

#include "common/result.h"
#include "eval/evaluated_scene.h"
#include "render/session.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace codelustrator::render {

struct RenderOptions {
    double scale = 1.0;
    uint32_t png_quality = 100;
};

struct ImageBuffer {
    uint32_t width = 0;
    uint32_t height = 0;
    // Packed ABGR8888 pixels (bytes [R, G, B, A] in memory on little-endian hosts).
    std::vector<uint32_t> pixels;
};

Result<ImageBuffer> render_scene(const RenderSession& session, const eval::EvaluatedScene& scene,
                                 const RenderOptions& options = {});

Result<bool> save_image_png(const RenderSession& session, const ImageBuffer& image,
                            const std::filesystem::path& output_path, uint32_t quality = 100);

Result<bool> render_scene_to_png(const RenderSession& session, const eval::EvaluatedScene& scene,
                                 const std::filesystem::path& output_path,
                                 const RenderOptions& options = {});

} // namespace codelustrator::render
