#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include <thorvg.h>

namespace codlustrator::render {

namespace fs = std::filesystem;

namespace {

uint8_t opacity_to_u8(double op) noexcept {
    const double clamped = std::clamp(op, 0.0, 1.0);
    return static_cast<uint8_t>(std::lround(clamped * 255.0));
}

tvg::Matrix to_tvg_matrix(const eval::Matrix3x3& m) noexcept {
    return tvg::Matrix{
        static_cast<float>(m.e11), static_cast<float>(m.e12), static_cast<float>(m.e13),
        static_cast<float>(m.e21), static_cast<float>(m.e22), static_cast<float>(m.e23),
        0.0f,                      0.0f,                      1.0f,
    };
}

tvg::StrokeCap to_tvg_cap(std::string_view cap) noexcept {
    if (cap == "round") return tvg::StrokeCap::Round;
    if (cap == "square") return tvg::StrokeCap::Square;
    return tvg::StrokeCap::Butt;
}

tvg::StrokeJoin to_tvg_join(std::string_view join) noexcept {
    if (join == "round") return tvg::StrokeJoin::Round;
    if (join == "bevel") return tvg::StrokeJoin::Bevel;
    return tvg::StrokeJoin::Miter;
}

void apply_shape_paint(tvg::Shape* shape, const std::optional<eval::EvaluatedPaint>& fill,
                       const std::optional<eval::EvaluatedStroke>& stroke) {
    if (fill.has_value() && fill->is_solid()) {
        const auto* c = fill->as_solid();
        shape->fill(c->r, c->g, c->b, c->a);
    }
    if (stroke.has_value() && stroke->width > 0.0) {
        shape->strokeWidth(static_cast<float>(stroke->width));
        if (const auto* sc = stroke->color.as_solid()) {
            shape->strokeFill(sc->r, sc->g, sc->b, sc->a);
        }
        shape->strokeCap(to_tvg_cap(stroke->cap));
        shape->strokeJoin(to_tvg_join(stroke->join));
    }
}

tvg::Paint* build_node_paint(const RenderSession& session, const eval::EvaluatedNode& node,
                             Diagnostics& diags) {
    if (!node.visible || node.opacity <= 0.0) {
        return nullptr;
    }

    tvg::Paint* paint = nullptr;

    if (const auto* r = std::get_if<eval::EvaluatedRect>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        shape->appendRect(0.0f, 0.0f, static_cast<float>(r->width), static_cast<float>(r->height),
                          static_cast<float>(r->rx), static_cast<float>(r->ry > 0.0 ? r->ry : r->rx));
        apply_shape_paint(shape, r->fill, r->stroke);
        paint = shape;
    } else if (const auto* c = std::get_if<eval::EvaluatedCircle>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        const float rad = static_cast<float>(c->r);
        shape->appendCircle(rad, rad, rad, rad);
        apply_shape_paint(shape, c->fill, c->stroke);
        paint = shape;
    } else if (const auto* e = std::get_if<eval::EvaluatedEllipse>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        const float rx = static_cast<float>(e->rx);
        const float ry = static_cast<float>(e->ry);
        shape->appendCircle(rx, ry, rx, ry);
        apply_shape_paint(shape, e->fill, e->stroke);
        paint = shape;
    } else if (const auto* l = std::get_if<eval::EvaluatedLine>(&node.payload)) {
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        shape->moveTo(static_cast<float>(l->x1), static_cast<float>(l->y1));
        shape->lineTo(static_cast<float>(l->x2), static_cast<float>(l->y2));
        apply_shape_paint(shape, std::nullopt, l->stroke);
        paint = shape;
    } else if (const auto* poly = std::get_if<eval::EvaluatedPolygon>(&node.payload)) {
        if (poly->points.empty()) return nullptr;
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        shape->moveTo(static_cast<float>(poly->points[0].x),
                      static_cast<float>(poly->points[0].y));
        for (size_t i = 1; i < poly->points.size(); ++i) {
            shape->lineTo(static_cast<float>(poly->points[i].x),
                          static_cast<float>(poly->points[i].y));
        }
        shape->close();
        apply_shape_paint(shape, poly->fill, poly->stroke);
        paint = shape;
    } else if (const auto* path = std::get_if<eval::EvaluatedPath>(&node.payload)) {
        if (path->commands.empty()) return nullptr;
        auto* shape = tvg::Shape::gen();
        if (!shape) return nullptr;
        for (const auto& cmd : path->commands) {
            switch (cmd.op) {
                case 'M':
                    shape->moveTo(static_cast<float>(cmd.x), static_cast<float>(cmd.y));
                    break;
                case 'L':
                    shape->lineTo(static_cast<float>(cmd.x), static_cast<float>(cmd.y));
                    break;
                case 'C':
                    shape->cubicTo(static_cast<float>(cmd.x1), static_cast<float>(cmd.y1),
                                   static_cast<float>(cmd.x2), static_cast<float>(cmd.y2),
                                   static_cast<float>(cmd.x), static_cast<float>(cmd.y));
                    break;
                case 'Z':
                    shape->close();
                    break;
                default:
                    break;
            }
        }
        apply_shape_paint(shape, path->fill, path->stroke);
        paint = shape;
    } else if (const auto* txt = std::get_if<eval::EvaluatedText>(&node.payload)) {
        if (txt->content.empty()) return nullptr;
        auto* t = tvg::Text::gen();
        if (!t) return nullptr;
        if (!txt->font_path.empty()) {
            std::string key;
            if (!session.ensure_font_loaded(txt->font_path, key)) {
                diags.add_error("E502",
                                "failed to load font '" + txt->font_path.string() + "' in ThorVG",
                                {});
                tvg::Paint::rel(t);
                return nullptr;
            }
            t->font(key.c_str());
        }
        t->size(static_cast<float>(txt->size_px));
        t->text(txt->content.c_str());
        double effective_opacity = node.opacity;
        if (txt->fill.has_value() && txt->fill->is_solid()) {
            const auto* c = txt->fill->as_solid();
            t->fill(c->r, c->g, c->b);
            effective_opacity *= (static_cast<double>(c->a) / 255.0);
        } else {
            t->fill(0, 0, 0);
        }
        if (txt->stroke.has_value() && txt->stroke->width > 0.0) {
            if (const auto* sc = txt->stroke->color.as_solid()) {
                t->outline(static_cast<float>(txt->stroke->width), sc->r, sc->g, sc->b);
            }
        }
        t->transform(to_tvg_matrix(node.local_transform));
        t->opacity(opacity_to_u8(effective_opacity));
        return t;
    } else if (const auto* img = std::get_if<eval::EvaluatedImage>(&node.payload)) {
        auto* pic = tvg::Picture::gen();
        if (!pic) return nullptr;
        if (pic->load(img->src_path.string().c_str()) != tvg::Result::Success) {
            diags.add_error("E503",
                            "failed to load image '" + img->src_path.string() + "' in ThorVG", {});
            tvg::Paint::rel(pic);
            return nullptr;
        }
        if (img->width > 0.0 && img->height > 0.0) {
            pic->size(static_cast<float>(img->width), static_cast<float>(img->height));
        }
        paint = pic;
    } else if (const auto* grp = std::get_if<eval::EvaluatedGroup>(&node.payload)) {
        auto* scene = tvg::Scene::gen();
        if (!scene) return nullptr;
        for (const auto& child : grp->children) {
            if (tvg::Paint* child_paint = build_node_paint(session, child, diags)) {
                if (scene->add(child_paint) != tvg::Result::Success) {
                    tvg::Paint::rel(child_paint);
                }
            }
        }
        paint = scene;
    }

    if (paint) {
        paint->transform(to_tvg_matrix(node.local_transform));
        paint->opacity(opacity_to_u8(node.opacity));
    }
    return paint;
}

unsigned long current_pid() noexcept {
#if defined(_WIN32)
    return static_cast<unsigned long>(_getpid());
#else
    return static_cast<unsigned long>(getpid());
#endif
}

} // namespace

Result<ImageBuffer> render_scene(const RenderSession& session, const eval::EvaluatedScene& scene,
                                 const RenderOptions& options) {
    if (!session.is_ready()) {
        return Result<ImageBuffer>::err("E500", "RenderSession is not initialized", {});
    }
    if (scene.artboard_w <= 0.0 || scene.artboard_h <= 0.0 || options.scale <= 0.0) {
        return Result<ImageBuffer>::err("E500", "invalid artboard dimensions or render scale", {});
    }

    const uint32_t out_w =
        static_cast<uint32_t>(std::max<long>(1L, std::lround(scene.artboard_w * options.scale)));
    const uint32_t out_h =
        static_cast<uint32_t>(std::max<long>(1L, std::lround(scene.artboard_h * options.scale)));

    auto canvas = std::unique_ptr<tvg::SwCanvas>(tvg::SwCanvas::gen());
    if (!canvas) {
        return Result<ImageBuffer>::err("E501", "failed to allocate ThorVG SwCanvas", {});
    }

    ImageBuffer out;
    out.width = out_w;
    out.height = out_h;
    out.pixels.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 0u);

    if (canvas->target(out.pixels.data(), out_w, out_w, out_h, tvg::ColorSpace::ABGR8888) !=
        tvg::Result::Success) {
        return Result<ImageBuffer>::err("E501", "failed to bind SwCanvas RGBA target buffer", {});
    }

    auto* root_scene = tvg::Scene::gen();
    if (!root_scene) {
        return Result<ImageBuffer>::err("E501", "failed to allocate ThorVG root scene", {});
    }

    if (scene.background.has_value() && scene.background->is_solid()) {
        const auto* bg_col = scene.background->as_solid();
        auto* bg = tvg::Shape::gen();
        if (bg) {
            bg->appendRect(0.0f, 0.0f, static_cast<float>(scene.artboard_w),
                           static_cast<float>(scene.artboard_h), 0.0f, 0.0f);
            bg->fill(bg_col->r, bg_col->g, bg_col->b, bg_col->a);
            if (root_scene->add(bg) != tvg::Result::Success) {
                tvg::Paint::rel(bg);
            }
        }
    }

    Diagnostics diags;
    for (const auto& node : scene.nodes) {
        if (tvg::Paint* p = build_node_paint(session, node, diags)) {
            if (root_scene->add(p) != tvg::Result::Success) {
                tvg::Paint::rel(p);
            }
        }
    }

    if (options.scale != 1.0) {
        root_scene->transform(
            to_tvg_matrix(eval::Matrix3x3::scale(options.scale, options.scale)));
    }

    if (canvas->add(root_scene) != tvg::Result::Success) {
        tvg::Paint::rel(root_scene);
        diags.add_error("E501", "failed to add root scene to SwCanvas", {});
        return Result<ImageBuffer>::err(std::move(diags));
    }

    if (canvas->draw(true) != tvg::Result::Success || canvas->sync() != tvg::Result::Success) {
        diags.add_error("E501", "ThorVG SwCanvas draw/sync failed", {});
        return Result<ImageBuffer>::err(std::move(diags));
    }

    if (diags.has_errors()) {
        return Result<ImageBuffer>::err(std::move(diags));
    }
    return Result<ImageBuffer>::ok(std::move(out), std::move(diags));
}

Result<bool> save_image_png(const RenderSession& session, const ImageBuffer& image,
                            const fs::path& output_path, uint32_t quality) {
    if (!session.is_ready()) {
        return Result<bool>::err("E500", "RenderSession is not initialized", {});
    }
    if (image.width == 0 || image.height == 0 ||
        image.pixels.size() != static_cast<size_t>(image.width) * static_cast<size_t>(image.height)) {
        return Result<bool>::err("E504", "invalid ImageBuffer for PNG export", {});
    }

    std::error_code ec;
    const fs::path parent = output_path.has_parent_path() ? output_path.parent_path() : fs::path(".");
    if (!fs::exists(parent, ec)) {
        fs::create_directories(parent, ec);
        if (ec) {
            return Result<bool>::err(
                "E504", "failed to create output directory '" + parent.string() + "'", {});
        }
    }

    // ThorVG Saver detects PNG strictly via the '.png' file extension.
    const std::string tmp_name =
        "." + output_path.stem().string() + ".codlustrator.tmp." + std::to_string(current_pid()) +
        ".png";
    const fs::path tmp_path = parent / tmp_name;

    auto* pic = tvg::Picture::gen();
    if (!pic) {
        return Result<bool>::err("E504", "failed to allocate ThorVG Picture for PNG export", {});
    }

    if (pic->load(image.pixels.data(), image.width, image.width, image.height,
                  tvg::ColorSpace::ABGR8888, /*userOwned=*/true) != tvg::Result::Success) {
        tvg::Paint::rel(pic);
        return Result<bool>::err("E504", "failed to wrap ImageBuffer in ThorVG Picture", {});
    }

    auto saver = std::unique_ptr<tvg::Saver>(tvg::Saver::gen());
    if (!saver) {
        tvg::Paint::rel(pic);
        return Result<bool>::err("E504", "failed to allocate ThorVG Saver", {});
    }

    // Note: Saver::save() takes ownership of `pic` and releases it internally.
    const tvg::Result save_res = saver->save(pic, tmp_path.string().c_str(), quality);
    if (save_res != tvg::Result::Success || saver->sync() != tvg::Result::Success) {
        fs::remove(tmp_path, ec);
        return Result<bool>::err("E504",
                                 "ThorVG PNG saver failed writing '" + tmp_path.string() + "'", {});
    }

    fs::rename(tmp_path, output_path, ec);
    if (ec) {
        fs::remove(tmp_path, ec);
        return Result<bool>::err("E504",
                                 "failed atomic rename to '" + output_path.string() + "'", {});
    }

    return Result<bool>::ok(true);
}

Result<bool> render_scene_to_png(const RenderSession& session, const eval::EvaluatedScene& scene,
                                 const fs::path& output_path, const RenderOptions& options) {
    auto img = render_scene(session, scene, options);
    if (!img.ok()) {
        return Result<bool>::err(img.take_diagnostics());
    }
    auto saved = save_image_png(session, img.value(), output_path, options.png_quality);
    if (!saved.ok()) {
        Diagnostics diags = img.take_diagnostics();
        diags.append(saved.take_diagnostics());
        return Result<bool>::err(std::move(diags));
    }
    return Result<bool>::ok(true, img.take_diagnostics());
}

} // namespace codlustrator::render
