#pragma once

#include "common/result.h"
#include "eval/evaluated_scene.h"
#include "eval/evaluator.h"
#include "ir/project.h"
#include "render/session.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace codlustrator::render {

struct DebugOverlayOptions {
    bool anchors = false;
    bool mesh = false;
    bool grid = false;
    double grid_step_px = 50.0;

    bool any() const noexcept { return anchors || mesh || grid; }
};

struct RenderOptions {
    double scale = 1.0;
    uint32_t png_quality = 100;
    DebugOverlayOptions debug;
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

struct AnimationExportOptions {
    double fps = 30.0;
    double scale = 1.0;
    bool transparent_gif = false;
    DebugOverlayOptions debug;
};

Result<bool> render_scene_to_png(const RenderSession& session, const eval::EvaluatedScene& scene,
                                 const std::filesystem::path& output_path,
                                 const RenderOptions& options = {});

Result<uint32_t> render_animation_to_gif(const RenderSession& session,
                                         const ir::ProjectIR& project,
                                         const eval::EvalOptions& base_eval_opts,
                                         const std::filesystem::path& output_gif,
                                         const AnimationExportOptions& anim_opts = {});

Result<uint32_t> render_animation_to_frames(const RenderSession& session,
                                            const ir::ProjectIR& project,
                                            const eval::EvalOptions& base_eval_opts,
                                            const std::filesystem::path& frames_dir,
                                            const AnimationExportOptions& anim_opts = {});

struct StoryboardOptions {
    uint32_t cols = 4;
    uint32_t rows = 2;
    double scale = 1.0;
    bool scale_explicit = false;
    DebugOverlayOptions debug;
};

Result<uint32_t> render_animation_storyboard(const RenderSession& session,
                                             const ir::ProjectIR& project,
                                             const eval::EvalOptions& base_eval_opts,
                                             const std::filesystem::path& output_png,
                                             const StoryboardOptions& sb_opts = {});

} // namespace codlustrator::render
