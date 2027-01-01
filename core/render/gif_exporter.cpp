#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include <tvgGifEncoder.h>

namespace codlustrator::render {

namespace fs = std::filesystem;

namespace {

unsigned long gif_pid() noexcept {
#if defined(_WIN32)
    return static_cast<unsigned long>(_getpid());
#else
    return static_cast<unsigned long>(getpid());
#endif
}

} // namespace

Result<uint32_t> render_animation_to_gif(const RenderSession& session, const ir::ProjectIR& project,
                                         const eval::EvalOptions& base_eval_opts,
                                         const fs::path& output_gif,
                                         const AnimationExportOptions& anim_opts) {
    if (!session.is_ready()) {
        return Result<uint32_t>::err("E500", "RenderSession is not initialized", {});
    }
    if (anim_opts.fps <= 0.0 || anim_opts.scale <= 0.0) {
        return Result<uint32_t>::err("E500", "invalid animation fps or render scale", {});
    }

    // Evaluate frame 0 to obtain timeline duration and artboard dimensions.
    eval::EvalOptions opts = base_eval_opts;
    opts.text_measurer = &session.text_measurer();
    opts.image_prober = &session.image_prober();
    opts.time_sec = 0.0;

    auto first_eval = eval::evaluate_project(project, opts);
    if (!first_eval.ok()) {
        return Result<uint32_t>::err(first_eval.take_diagnostics());
    }
    const double duration = first_eval.value().duration_sec;
    if (duration <= 0.0) {
        return Result<uint32_t>::err(
            "E505", "scene has no 'timeline' with positive duration for GIF export", {});
    }

    const uint32_t total_frames =
        static_cast<uint32_t>(std::max<long>(1L, std::lround(duration * anim_opts.fps)));
    auto frame_delay_cs = [&](uint32_t frame_idx) -> uint32_t {
        const long start_cs = std::lround(static_cast<double>(frame_idx) * 100.0 / anim_opts.fps);
        const long end_cs =
            std::lround(static_cast<double>(frame_idx + 1u) * 100.0 / anim_opts.fps);
        return static_cast<uint32_t>(std::max<long>(1L, end_cs - start_cs));
    };

    RenderOptions ropts;
    ropts.scale = anim_opts.scale;
    ropts.debug = anim_opts.debug;
    auto first_img = render_scene(session, first_eval.value(), ropts);
    if (!first_img.ok()) {
        return Result<uint32_t>::err(first_img.take_diagnostics());
    }

    const uint32_t w = first_img.value().width;
    const uint32_t h = first_img.value().height;

    std::error_code ec;
    const fs::path parent = output_gif.has_parent_path() ? output_gif.parent_path() : fs::path(".");
    if (!fs::exists(parent, ec)) {
        fs::create_directories(parent, ec);
        if (ec) {
            return Result<uint32_t>::err(
                "E504", "failed to create output directory '" + parent.string() + "'", {});
        }
    }

    const fs::path tmp_gif = parent / ("." + output_gif.stem().string() + ".codlustrator.tmp." +
                                       std::to_string(gif_pid()) + ".gif");

    const uint32_t delay0 = frame_delay_cs(0);
    GifWriter writer{};
    if (!gifBegin(&writer, tmp_gif.string().c_str(), w, h, delay0)) {
        fs::remove(tmp_gif, ec);
        return Result<uint32_t>::err("E504", "failed to initialize GIF encoder", {});
    }

    Diagnostics diags;
    diags.append(first_eval.take_diagnostics());

    const bool transparent = anim_opts.transparent_gif || !first_eval.value().background.has_value();

    if (!gifWriteFrame(&writer, reinterpret_cast<const uint8_t*>(first_img.value().pixels.data()),
                       w, h, delay0, transparent)) {
        gifEnd(&writer);
        fs::remove(tmp_gif, ec);
        return Result<uint32_t>::err("E504", "failed to encode GIF frame 0", {});
    }

    for (uint32_t frame = 1; frame < total_frames; ++frame) {
        opts.time_sec = static_cast<double>(frame) / anim_opts.fps;
        auto ev = eval::evaluate_project(project, opts);
        if (!ev.ok()) {
            gifEnd(&writer);
            fs::remove(tmp_gif, ec);
            diags.append(ev.take_diagnostics());
            return Result<uint32_t>::err(std::move(diags));
        }

        auto img = render_scene(session, ev.value(), ropts);
        if (!img.ok()) {
            gifEnd(&writer);
            fs::remove(tmp_gif, ec);
            diags.append(img.take_diagnostics());
            return Result<uint32_t>::err(std::move(diags));
        }

        if (!gifWriteFrame(&writer, reinterpret_cast<const uint8_t*>(img.value().pixels.data()), w,
                           h, frame_delay_cs(frame), transparent)) {
            gifEnd(&writer);
            fs::remove(tmp_gif, ec);
            return Result<uint32_t>::err(
                "E504", "failed to encode GIF frame " + std::to_string(frame), {});
        }
    }

    if (!gifEnd(&writer)) {
        fs::remove(tmp_gif, ec);
        return Result<uint32_t>::err("E504", "failed to finalize GIF file", {});
    }

    fs::rename(tmp_gif, output_gif, ec);
    if (ec) {
        fs::remove(tmp_gif, ec);
        return Result<uint32_t>::err(
            "E504", "failed atomic rename to '" + output_gif.string() + "'", {});
    }

    return Result<uint32_t>::ok(total_frames, std::move(diags));
}

Result<uint32_t> render_animation_to_frames(const RenderSession& session,
                                            const ir::ProjectIR& project,
                                            const eval::EvalOptions& base_eval_opts,
                                            const fs::path& frames_dir,
                                            const AnimationExportOptions& anim_opts) {
    if (!session.is_ready()) {
        return Result<uint32_t>::err("E500", "RenderSession is not initialized", {});
    }
    if (anim_opts.fps <= 0.0 || anim_opts.scale <= 0.0) {
        return Result<uint32_t>::err("E500", "invalid animation fps or render scale", {});
    }

    eval::EvalOptions opts = base_eval_opts;
    opts.text_measurer = &session.text_measurer();
    opts.time_sec = 0.0;

    auto first_eval = eval::evaluate_project(project, opts);
    if (!first_eval.ok()) {
        return Result<uint32_t>::err(first_eval.take_diagnostics());
    }
    const double duration = first_eval.value().duration_sec;
    if (duration <= 0.0) {
        return Result<uint32_t>::err(
            "E505", "scene has no 'timeline' with positive duration for frame export", {});
    }

    std::error_code ec;
    fs::create_directories(frames_dir, ec);
    if (ec) {
        return Result<uint32_t>::err(
            "E504", "failed to create frames directory '" + frames_dir.string() + "'", {});
    }

    const uint32_t total_frames =
        static_cast<uint32_t>(std::max<long>(1L, std::lround(duration * anim_opts.fps)));

    RenderOptions ropts;
    ropts.scale = anim_opts.scale;
    ropts.debug = anim_opts.debug;
    Diagnostics diags;
    diags.append(first_eval.take_diagnostics());

    for (uint32_t frame = 0; frame < total_frames; ++frame) {
        const eval::EvaluatedScene* scene_ptr = nullptr;
        std::optional<eval::EvaluatedScene> evaluated_storage;
        if (frame == 0) {
            scene_ptr = &first_eval.value();
        } else {
            opts.time_sec = static_cast<double>(frame) / anim_opts.fps;
            auto ev = eval::evaluate_project(project, opts);
            if (!ev.ok()) {
                diags.append(ev.take_diagnostics());
                return Result<uint32_t>::err(std::move(diags));
            }
            evaluated_storage = ev.take_value();
            scene_ptr = &(*evaluated_storage);
        }

        char fname[32];
        std::snprintf(fname, sizeof(fname), "frame_%04u.png", frame + 1);
        auto saved = render_scene_to_png(session, *scene_ptr, frames_dir / fname, ropts);
        if (!saved.ok()) {
            diags.append(saved.take_diagnostics());
            return Result<uint32_t>::err(std::move(diags));
        }
    }

    return Result<uint32_t>::ok(total_frames, std::move(diags));
}

} // namespace codlustrator::render
