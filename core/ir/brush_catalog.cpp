#include "ir/brush_catalog.h"

#include <array>

namespace codlustrator::ir {

namespace {

constexpr std::array<std::string_view, 8> kBrushMediums = {{
    "ink",
    "pen",
    "marker",
    "pencil",
    "charcoal",
    "paint",
    "pastel",
    "geometric",
}};

constexpr std::array<std::string_view, 15> kBrushTags = {{
    // Style tags
    "anime",
    "manga",
    "comic",
    "cartoon",
    "painterly",
    "sketch",
    "editorial",
    "calligraphy",
    // Trait tags
    "tapered",
    "organic",
    "textured",
    "clean",
    "bold",
    "fine",
    "line-boil",
}};

WidthProfileSampleIR wp(double t, double w) {
    WidthProfileSampleIR s;
    s.t = t;
    s.width = w;
    return s;
}

BrushVariantIR make_profile_variant(std::initializer_list<WidthProfileSampleIR> pts,
                                    BrushInterpolation interp = BrushInterpolation::Smooth) {
    BrushVariantIR v;
    v.profile.assign(pts.begin(), pts.end());
    v.interpolation = interp;
    return v;
}

BrushVariantIR make_calligraphic_variant(double nib_angle_deg, double roundness) {
    BrushVariantIR v;
    v.nib_angle_deg = nib_angle_deg;
    v.roundness = roundness;
    return v;
}

BrushVariantIR make_art_variant(const char* d, ArtBrushBodyMode mode, double cap_start,
                                double cap_end, double grain_scale = 1.0) {
    BrushVariantIR v;
    v.silhouette_d = d;
    v.body_mode = mode;
    v.cap_start = cap_start;
    v.cap_end = cap_end;
    v.grain_scale = grain_scale;
    return v;
}

BrushIR make_brush(const char* id, BrushType type, BrushMedium medium,
                   std::initializer_list<const char*> tags, double min_w, double max_w,
                   const char* desc, std::vector<BrushVariantIR> variants) {
    BrushIR b;
    b.id = id;
    b.type = type;
    b.medium = medium;
    b.tags.reserve(tags.size());
    for (const char* t : tags) b.tags.emplace_back(t);
    b.recommended_width = std::make_pair(min_w, max_w);
    b.description = desc;
    b.variants = std::move(variants);
    return b;
}

std::vector<BrushIR> build_std_brushes() {
    std::vector<BrushIR> list;
    list.reserve(17);

    // Taper & Pen (6)
    list.push_back(make_brush(
        "taper", BrushType::WidthProfile, BrushMedium::Geometric, {"clean", "tapered"}, 1.0, 12.0,
        "Symmetric smooth taper from 0 to full width and back to 0",
        {make_profile_variant({wp(0.0, 0.0), wp(0.5, 1.0), wp(1.0, 0.0)})}));

    list.push_back(make_brush(
        "taper_in", BrushType::WidthProfile, BrushMedium::Geometric, {"clean", "tapered"}, 1.0,
        12.0, "Smooth lead-in taper from 0 to full width",
        {make_profile_variant({wp(0.0, 0.0), wp(0.35, 0.85), wp(1.0, 1.0)})}));

    list.push_back(make_brush(
        "taper_out", BrushType::WidthProfile, BrushMedium::Geometric, {"clean", "tapered"}, 1.0,
        12.0, "Smooth tail taper from full width down to 0",
        {make_profile_variant({wp(0.0, 1.0), wp(0.65, 0.85), wp(1.0, 0.0)})}));

    list.push_back(make_brush(
        "gpen", BrushType::WidthProfile, BrushMedium::Pen,
        {"manga", "anime", "comic", "tapered", "clean", "organic"}, 1.5, 6.0,
        "Classic manga G-pen nib with crisp tapered tips and expressive swell",
        {
            make_profile_variant({wp(0.0, 0.12), wp(0.14, 0.82), wp(0.45, 1.05), wp(0.8, 0.78),
                                  wp(1.0, 0.08)}),
            make_profile_variant({wp(0.0, 0.08), wp(0.18, 0.92), wp(0.52, 0.98), wp(0.82, 0.72),
                                  wp(1.0, 0.1)}),
            make_profile_variant({wp(0.0, 0.14), wp(0.12, 0.76), wp(0.38, 1.08), wp(0.75, 0.85),
                                  wp(1.0, 0.06)}),
        }));

    list.push_back(make_brush(
        "marupen", BrushType::WidthProfile, BrushMedium::Pen,
        {"manga", "anime", "fine", "tapered", "clean"}, 0.8, 3.0,
        "Fine marupen detailing nib with delicate needle-like ends",
        {
            make_profile_variant({wp(0.0, 0.08), wp(0.2, 0.88), wp(0.5, 1.0), wp(0.82, 0.82),
                                  wp(1.0, 0.06)}),
            make_profile_variant({wp(0.0, 0.06), wp(0.16, 0.8), wp(0.55, 1.02), wp(0.85, 0.86),
                                  wp(1.0, 0.08)}),
            make_profile_variant({wp(0.0, 0.1), wp(0.24, 0.95), wp(0.48, 0.94), wp(0.78, 0.78),
                                  wp(1.0, 0.05)}),
        }));

    list.push_back(make_brush(
        "monoline_soft", BrushType::WidthProfile, BrushMedium::Pen,
        {"cartoon", "editorial", "clean", "organic"}, 1.5, 8.0,
        "Nearly uniform pen stroke with subtle hand-pressure breathing",
        {
            make_profile_variant({wp(0.0, 0.84), wp(0.25, 1.02), wp(0.55, 0.94), wp(0.8, 1.03),
                                  wp(1.0, 0.82)}),
            make_profile_variant({wp(0.0, 0.8), wp(0.3, 0.96), wp(0.6, 1.04), wp(0.85, 0.92),
                                  wp(1.0, 0.86)}),
            make_profile_variant({wp(0.0, 0.88), wp(0.2, 1.05), wp(0.5, 0.9), wp(0.78, 1.0),
                                  wp(1.0, 0.8)}),
        }));

    // Ink & Calligraphy (7)
    list.push_back(make_brush(
        "brush_pen", BrushType::WidthProfile, BrushMedium::Ink,
        {"manga", "comic", "calligraphy", "tapered", "bold", "organic"}, 3.0, 14.0,
        "Expressive sumi brush pen with dynamic heavy belly and whipped tail",
        {
            make_profile_variant({wp(0.0, 0.15), wp(0.12, 0.7), wp(0.34, 1.18), wp(0.62, 0.92),
                                  wp(0.84, 0.42), wp(1.0, 0.04)}),
            make_profile_variant({wp(0.0, 0.1), wp(0.16, 0.95), wp(0.42, 1.12), wp(0.68, 0.78),
                                  wp(0.88, 0.34), wp(1.0, 0.05)}),
            make_profile_variant({wp(0.0, 0.18), wp(0.1, 0.62), wp(0.3, 1.22), wp(0.58, 0.86),
                                  wp(0.82, 0.48), wp(1.0, 0.03)}),
        }));

    list.push_back(make_brush(
        "ink_rough", BrushType::ArtBrush, BrushMedium::Ink,
        {"comic", "sketch", "organic", "textured", "bold"}, 2.0, 12.0,
        "Toothy hand-inked nib contour with subtle edge wobble",
        {
            make_art_variant(
                "M 0 0 L 0.06 0.68 L 0.14 0.92 L 0.23 0.74 L 0.32 1.02 L 0.42 0.8 L 0.52 0.98 "
                "L 0.62 0.76 L 0.72 1.04 L 0.82 0.82 L 0.9 0.88 L 0.96 0.55 L 1 0 "
                "L 0.95 -0.6 L 0.88 -0.84 L 0.78 -0.7 L 0.68 -1.0 L 0.58 -0.78 L 0.48 -0.96 "
                "L 0.38 -0.74 L 0.28 -1.02 L 0.18 -0.78 L 0.1 -0.9 L 0.04 -0.58 Z",
                ArtBrushBodyMode::Repeat, 0.12, 0.12, 0.85),
            make_art_variant(
                "M 0 0 L 0.05 0.58 L 0.12 0.86 L 0.21 1.04 L 0.3 0.78 L 0.4 0.95 L 0.5 0.72 "
                "L 0.6 1.0 L 0.7 0.8 L 0.8 0.96 L 0.89 0.74 L 0.95 0.62 L 1 0 "
                "L 0.96 -0.52 L 0.88 -0.92 L 0.77 -0.74 L 0.67 -0.96 L 0.57 -0.82 L 0.46 -1.04 "
                "L 0.36 -0.76 L 0.26 -0.94 L 0.16 -0.72 L 0.08 -0.86 L 0.04 -0.5 Z",
                ArtBrushBodyMode::Repeat, 0.12, 0.12, 0.8),
            make_art_variant(
                "M 0 0 L 0.07 0.72 L 0.16 0.82 L 0.26 1.0 L 0.36 0.74 L 0.46 0.92 L 0.56 1.04 "
                "L 0.66 0.78 L 0.76 0.92 L 0.86 0.72 L 0.94 0.58 L 1 0 "
                "L 0.94 -0.64 L 0.85 -0.8 L 0.75 -1.02 L 0.65 -0.76 L 0.55 -0.94 L 0.45 -0.74 "
                "L 0.35 -0.98 L 0.25 -0.82 L 0.15 -0.92 L 0.07 -0.68 Z",
                ArtBrushBodyMode::Repeat, 0.12, 0.12, 0.9),
        }));

    list.push_back(make_brush(
        "dry_brush", BrushType::ArtBrush, BrushMedium::Ink,
        {"painterly", "manga", "comic", "textured", "organic", "bold"}, 5.0, 24.0,
        "Split-bristle dry ink brush with jagged streaks and paper drag specks",
        {
            make_art_variant(
                "M 0 0.1 L 0.08 0.72 L 0.15 0.94 L 0.24 0.62 L 0.34 0.98 L 0.44 0.54 L 0.55 0.9 "
                "L 0.66 0.48 L 0.76 0.88 L 0.86 0.58 L 0.94 0.38 L 1 0.08 "
                "L 0.94 -0.44 L 0.84 -0.86 L 0.74 -0.52 L 0.62 -0.94 L 0.52 -0.6 L 0.4 -0.96 "
                "L 0.3 -0.56 L 0.2 -0.92 L 0.1 -0.68 L 0.03 -0.22 Z "
                "M 0.2 0.98 L 0.46 0.98 L 0.44 1.08 L 0.22 1.08 Z "
                "M 0.52 -1.06 L 0.8 -1.06 L 0.78 -0.96 L 0.54 -0.96 Z",
                ArtBrushBodyMode::Repeat, 0.14, 0.14, 1.0),
            make_art_variant(
                "M 0 0.05 L 0.09 0.64 L 0.18 0.98 L 0.28 0.5 L 0.38 0.92 L 0.48 0.6 L 0.6 0.98 "
                "L 0.72 0.44 L 0.82 0.82 L 0.92 0.42 L 1 0.04 "
                "L 0.92 -0.38 L 0.82 -0.9 L 0.7 -0.48 L 0.58 -0.88 L 0.46 -0.54 L 0.34 -0.98 "
                "L 0.24 -0.62 L 0.14 -0.84 L 0.04 -0.3 Z "
                "M 0.24 -1.08 L 0.56 -1.08 L 0.54 -0.98 L 0.26 -0.98 Z "
                "M 0.58 0.96 L 0.82 0.96 L 0.8 1.06 L 0.6 1.06 Z",
                ArtBrushBodyMode::Repeat, 0.14, 0.14, 0.95),
            make_art_variant(
                "M 0 0 L 0.07 0.78 L 0.16 0.58 L 0.26 0.96 L 0.36 0.62 L 0.46 0.94 L 0.58 0.48 "
                "L 0.68 0.92 L 0.78 0.56 L 0.88 0.76 L 0.96 0.34 L 1 0 "
                "L 0.94 -0.5 L 0.84 -0.78 L 0.74 -0.44 L 0.64 -0.96 L 0.52 -0.58 L 0.42 -0.92 "
                "L 0.3 -0.5 L 0.2 -0.94 L 0.1 -0.64 L 0.03 -0.18 Z "
                "M 0.3 0.98 L 0.68 0.98 L 0.65 1.08 L 0.33 1.08 Z",
                ArtBrushBodyMode::Repeat, 0.14, 0.14, 1.05),
        }));

    list.push_back(make_brush(
        "calligraphy_45", BrushType::Calligraphic, BrushMedium::Ink,
        {"calligraphy", "editorial", "clean"}, 2.0, 14.0,
        "Classic 45-degree broad-edge calligraphic nib",
        {make_calligraphic_variant(45.0, 0.22)}));

    list.push_back(make_brush(
        "calligraphy_30", BrushType::Calligraphic, BrushMedium::Ink,
        {"calligraphy", "editorial", "clean"}, 2.0, 14.0,
        "30-degree italic calligraphic nib for crisp editorial strokes",
        {make_calligraphic_variant(30.0, 0.25)}));

    list.push_back(make_brush(
        "marker", BrushType::Calligraphic, BrushMedium::Marker,
        {"comic", "cartoon", "editorial", "bold", "clean"}, 4.0, 20.0,
        "Broad chisel-tip illustration marker nib",
        {make_calligraphic_variant(35.0, 0.35)}));

    list.push_back(make_brush(
        "cartoon_boil", BrushType::ArtBrush, BrushMedium::Ink,
        {"cartoon", "line-boil", "organic", "bold"}, 2.5, 10.0,
        "3-frame phase-shifted wobble ink brush designed for animated line boil",
        {
            make_art_variant(
                "M 0 0 L 0.05 0.72 L 0.14 0.98 L 0.26 0.82 L 0.38 1.04 L 0.5 0.78 L 0.62 1.02 "
                "L 0.74 0.84 L 0.86 0.98 L 0.95 0.68 L 1 0 "
                "L 0.95 -0.66 L 0.86 -0.96 L 0.74 -0.78 L 0.62 -1.04 L 0.5 -0.82 L 0.38 -0.98 "
                "L 0.26 -0.76 L 0.14 -1.02 L 0.05 -0.7 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.75),
            make_art_variant(
                "M 0 0 L 0.05 0.66 L 0.14 0.82 L 0.26 1.04 L 0.38 0.78 L 0.5 1.02 L 0.62 0.8 "
                "L 0.74 1.0 L 0.86 0.78 L 0.95 0.74 L 1 0 "
                "L 0.95 -0.76 L 0.86 -0.82 L 0.74 -1.04 L 0.62 -0.78 L 0.5 -1.0 L 0.38 -0.82 "
                "L 0.26 -1.02 L 0.14 -0.78 L 0.05 -0.64 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.75),
            make_art_variant(
                "M 0 0 L 0.05 0.78 L 0.14 0.92 L 0.26 0.76 L 0.38 0.98 L 0.5 1.04 L 0.62 0.78 "
                "L 0.74 0.96 L 0.86 1.02 L 0.95 0.62 L 1 0 "
                "L 0.95 -0.62 L 0.86 -1.02 L 0.74 -0.84 L 0.62 -0.94 L 0.5 -0.76 L 0.38 -1.04 "
                "L 0.26 -0.84 L 0.14 -0.92 L 0.05 -0.76 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.75),
        }));

    // Painterly & Sketch (4)
    list.push_back(make_brush(
        "charcoal_fine", BrushType::ArtBrush, BrushMedium::Charcoal,
        {"sketch", "painterly", "fine", "textured", "organic"}, 1.5, 6.0,
        "Fine-grain sketching charcoal stick with broken paper edge",
        {
            make_art_variant(
                "M 0 0 L 0.06 0.56 L 0.12 0.88 L 0.19 0.64 L 0.26 0.96 L 0.33 0.7 L 0.41 0.92 "
                "L 0.49 0.62 L 0.57 0.98 L 0.65 0.68 L 0.73 0.9 L 0.81 0.66 L 0.89 0.86 "
                "L 0.95 0.52 L 1 0 "
                "L 0.95 -0.54 L 0.88 -0.9 L 0.8 -0.62 L 0.72 -0.94 L 0.64 -0.66 L 0.56 -0.98 "
                "L 0.48 -0.7 L 0.4 -0.92 L 0.32 -0.64 L 0.24 -0.96 L 0.16 -0.68 L 0.08 -0.84 "
                "L 0.04 -0.5 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.7),
            make_art_variant(
                "M 0 0 L 0.05 0.62 L 0.13 0.76 L 0.21 0.98 L 0.29 0.62 L 0.37 0.88 L 0.45 0.7 "
                "L 0.53 0.94 L 0.61 0.64 L 0.69 0.96 L 0.77 0.72 L 0.85 0.9 L 0.93 0.58 L 1 0 "
                "L 0.94 -0.6 L 0.86 -0.84 L 0.78 -0.68 L 0.7 -0.96 L 0.62 -0.62 L 0.54 -0.9 "
                "L 0.46 -0.68 L 0.38 -0.98 L 0.3 -0.6 L 0.22 -0.88 L 0.14 -0.72 L 0.06 -0.66 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.68),
            make_art_variant(
                "M 0 0 L 0.07 0.66 L 0.15 0.92 L 0.23 0.66 L 0.31 0.88 L 0.39 0.98 L 0.47 0.6 "
                "L 0.55 0.9 L 0.63 0.7 L 0.71 0.96 L 0.79 0.62 L 0.87 0.92 L 0.94 0.62 L 1 0 "
                "L 0.94 -0.58 L 0.86 -0.92 L 0.78 -0.64 L 0.7 -0.88 L 0.62 -0.96 L 0.54 -0.66 "
                "L 0.46 -0.94 L 0.38 -0.62 L 0.3 -0.9 L 0.22 -0.68 L 0.14 -0.88 L 0.06 -0.58 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.72),
        }));

    list.push_back(make_brush(
        "charcoal_broad", BrushType::ArtBrush, BrushMedium::Charcoal,
        {"sketch", "painterly", "bold", "textured", "organic"}, 6.0, 28.0,
        "Broad side-held charcoal block with crumbly edges",
        {
            make_art_variant(
                "M 0 0.3 L 0.06 0.86 L 0.14 0.74 L 0.24 1.0 L 0.34 0.68 L 0.44 0.96 L 0.54 0.76 "
                "L 0.64 1.02 L 0.74 0.72 L 0.84 0.94 L 0.94 0.76 L 1 0.28 "
                "L 0.94 -0.74 L 0.84 -0.96 L 0.74 -0.7 L 0.64 -0.98 L 0.54 -0.72 L 0.44 -1.0 "
                "L 0.34 -0.74 L 0.24 -0.92 L 0.14 -0.68 L 0.06 -0.84 L 0 -0.26 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.9),
            make_art_variant(
                "M 0 0.28 L 0.07 0.78 L 0.16 0.98 L 0.26 0.7 L 0.36 0.94 L 0.46 0.72 L 0.56 1.0 "
                "L 0.66 0.76 L 0.76 0.92 L 0.86 0.7 L 0.94 0.82 L 1 0.26 "
                "L 0.94 -0.8 L 0.84 -0.7 L 0.74 -1.0 L 0.64 -0.74 L 0.54 -0.94 L 0.44 -0.68 "
                "L 0.34 -0.98 L 0.24 -0.74 L 0.14 -0.94 L 0.06 -0.72 L 0 -0.3 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.88),
            make_art_variant(
                "M 0 0.32 L 0.06 0.9 L 0.15 0.7 L 0.25 0.96 L 0.35 0.76 L 0.45 1.02 L 0.55 0.68 "
                "L 0.65 0.92 L 0.75 0.76 L 0.85 1.0 L 0.94 0.72 L 1 0.28 "
                "L 0.94 -0.76 L 0.85 -0.94 L 0.75 -0.72 L 0.65 -0.96 L 0.55 -0.76 L 0.45 -0.94 "
                "L 0.35 -0.68 L 0.25 -0.98 L 0.15 -0.72 L 0.06 -0.88 L 0 -0.28 Z",
                ArtBrushBodyMode::Repeat, 0.1, 0.1, 0.92),
        }));

    list.push_back(make_brush(
        "flat_bristle", BrushType::ArtBrush, BrushMedium::Paint,
        {"painterly", "bold", "textured", "organic"}, 6.0, 30.0,
        "Square flat oil/acrylic bristle brush with raked ends",
        {
            make_art_variant(
                "M 0 0.72 L 0.08 0.94 L 0.2 0.86 L 0.34 0.98 L 0.48 0.88 L 0.62 0.96 L 0.76 0.86 "
                "L 0.9 0.94 L 1 0.68 L 0.96 0.32 L 1 0.08 L 0.96 -0.28 L 1 -0.66 "
                "L 0.9 -0.92 L 0.76 -0.84 L 0.62 -0.98 L 0.48 -0.86 L 0.34 -0.94 L 0.2 -0.86 "
                "L 0.08 -0.92 L 0 -0.68 L 0.04 -0.3 L 0 -0.06 L 0.04 0.28 Z",
                ArtBrushBodyMode::Repeat, 0.08, 0.08, 1.1),
            make_art_variant(
                "M 0 0.7 L 0.1 0.96 L 0.24 0.88 L 0.38 0.94 L 0.52 0.86 L 0.66 0.98 L 0.8 0.88 "
                "L 0.92 0.94 L 1 0.7 L 0.95 0.36 L 1 0.02 L 0.95 -0.34 L 1 -0.68 "
                "L 0.92 -0.96 L 0.8 -0.86 L 0.66 -0.94 L 0.52 -0.88 L 0.38 -0.98 L 0.24 -0.86 "
                "L 0.1 -0.94 L 0 -0.7 L 0.05 -0.34 L 0 0.02 L 0.05 0.34 Z",
                ArtBrushBodyMode::Repeat, 0.08, 0.08, 1.05),
            make_art_variant(
                "M 0 0.66 L 0.08 0.92 L 0.22 0.96 L 0.36 0.86 L 0.5 0.98 L 0.64 0.86 L 0.78 0.96 "
                "L 0.92 0.9 L 1 0.64 L 0.96 0.26 L 1 -0.04 L 0.96 -0.36 L 1 -0.72 "
                "L 0.9 -0.94 L 0.76 -0.88 L 0.62 -0.96 L 0.48 -0.84 L 0.34 -0.96 L 0.2 -0.88 "
                "L 0.08 -0.94 L 0 -0.66 L 0.04 -0.26 L 0 0.06 L 0.04 0.36 Z",
                ArtBrushBodyMode::Repeat, 0.08, 0.08, 1.15),
        }));

    list.push_back(make_brush(
        "soft_pastel", BrushType::ArtBrush, BrushMedium::Pastel,
        {"painterly", "sketch", "textured", "organic"}, 5.0, 24.0,
        "Soft chalk pastel stroke with rounded dusty contour",
        {
            make_art_variant(
                "M 0 0 L 0.04 0.48 L 0.1 0.8 L 0.2 0.92 L 0.32 0.84 L 0.44 0.98 L 0.56 0.86 "
                "L 0.68 0.94 L 0.8 0.82 L 0.9 0.88 L 0.96 0.52 L 1 0 "
                "L 0.96 -0.5 L 0.9 -0.84 L 0.78 -0.96 L 0.66 -0.84 L 0.54 -0.94 L 0.42 -0.86 "
                "L 0.3 -0.98 L 0.18 -0.82 L 0.1 -0.84 L 0.04 -0.46 Z",
                ArtBrushBodyMode::Repeat, 0.12, 0.12, 0.95),
            make_art_variant(
                "M 0 0 L 0.04 0.52 L 0.12 0.84 L 0.24 0.94 L 0.36 0.82 L 0.48 0.92 L 0.6 0.98 "
                "L 0.72 0.84 L 0.84 0.92 L 0.92 0.76 L 0.97 0.44 L 1 0 "
                "L 0.97 -0.46 L 0.9 -0.82 L 0.78 -0.92 L 0.66 -0.96 L 0.54 -0.82 L 0.42 -0.94 "
                "L 0.3 -0.84 L 0.18 -0.94 L 0.1 -0.78 L 0.04 -0.48 Z",
                ArtBrushBodyMode::Repeat, 0.12, 0.12, 0.9),
            make_art_variant(
                "M 0 0 L 0.05 0.54 L 0.12 0.78 L 0.22 0.96 L 0.34 0.86 L 0.46 0.96 L 0.58 0.84 "
                "L 0.7 0.98 L 0.82 0.86 L 0.91 0.8 L 0.96 0.48 L 1 0 "
                "L 0.96 -0.48 L 0.9 -0.8 L 0.8 -0.94 L 0.68 -0.84 L 0.56 -0.98 L 0.44 -0.82 "
                "L 0.32 -0.92 L 0.2 -0.86 L 0.1 -0.82 L 0.05 -0.5 Z",
                ArtBrushBodyMode::Repeat, 0.12, 0.12, 1.0),
        }));

    return list;
}

} // namespace

std::span<const std::string_view> all_brush_mediums() noexcept {
    return kBrushMediums;
}

std::optional<BrushMedium> parse_brush_medium(std::string_view name) noexcept {
    if (name == "ink") return BrushMedium::Ink;
    if (name == "pen") return BrushMedium::Pen;
    if (name == "marker") return BrushMedium::Marker;
    if (name == "pencil") return BrushMedium::Pencil;
    if (name == "charcoal") return BrushMedium::Charcoal;
    if (name == "paint") return BrushMedium::Paint;
    if (name == "pastel") return BrushMedium::Pastel;
    if (name == "geometric") return BrushMedium::Geometric;
    return std::nullopt;
}

std::string_view brush_medium_name(BrushMedium medium) noexcept {
    switch (medium) {
        case BrushMedium::Ink: return "ink";
        case BrushMedium::Pen: return "pen";
        case BrushMedium::Marker: return "marker";
        case BrushMedium::Pencil: return "pencil";
        case BrushMedium::Charcoal: return "charcoal";
        case BrushMedium::Paint: return "paint";
        case BrushMedium::Pastel: return "pastel";
        case BrushMedium::Geometric: return "geometric";
    }
    return "ink";
}

std::span<const std::string_view> all_brush_tags() noexcept {
    return kBrushTags;
}

bool is_canonical_brush_tag(std::string_view tag) noexcept {
    for (std::string_view t : kBrushTags) {
        if (t == tag) return true;
    }
    return false;
}

std::string_view brush_type_name(BrushType type) noexcept {
    switch (type) {
        case BrushType::WidthProfile: return "width_profile";
        case BrushType::Calligraphic: return "calligraphic";
        case BrushType::ArtBrush: return "art_brush";
    }
    return "width_profile";
}

const std::vector<BrushIR>& std_brushes() noexcept {
    static const std::vector<BrushIR> kCatalog = build_std_brushes();
    return kCatalog;
}

const BrushIR* find_std_brush(std::string_view id) noexcept {
    const auto& list = std_brushes();
    for (const auto& b : list) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

} // namespace codlustrator::ir
