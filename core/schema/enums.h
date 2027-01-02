#pragma once

#include "ir/deform.h"
#include "ir/effects.h"
#include "ir/graphic.h"
#include "ir/node.h"
#include "ir/paint.h"
#include "ir/resources.h"
#include "toon/codec.h"

namespace codlustrator::schema {

inline constexpr auto kGraphicKindSpec = toon::make_enum_spec<ir::GraphicKind>(
    "GraphicKind", {
                       {ir::GraphicKind::Scene, "scene"},
                       {ir::GraphicKind::Template, "template"},
                       {ir::GraphicKind::Component, "component"},
                   });

inline constexpr auto kParamTypeSpec = toon::make_enum_spec<ir::ParamType>(
    "ParamType", {
                     {ir::ParamType::Length, "Length"},
                     {ir::ParamType::Number, "Number"},
                     {ir::ParamType::String, "String"},
                     {ir::ParamType::Color, "Color"},
                     {ir::ParamType::Bool, "Bool"},
                     {ir::ParamType::Palette, "Palette"},
                     {ir::ParamType::Font, "Font"},
                     {ir::ParamType::Style, "Style"},
                     {ir::ParamType::Brush, "Brush"},
                 });

inline constexpr auto kBlendModeSpec = toon::make_enum_spec<ir::BlendMode>(
    "BlendMode", {
                     {ir::BlendMode::Normal, "normal"},
                     {ir::BlendMode::Multiply, "multiply"},
                     {ir::BlendMode::Screen, "screen"},
                     {ir::BlendMode::Overlay, "overlay"},
                     {ir::BlendMode::Darken, "darken"},
                     {ir::BlendMode::Lighten, "lighten"},
                     {ir::BlendMode::ColorDodge, "color-dodge"},
                     {ir::BlendMode::ColorBurn, "color-burn"},
                     {ir::BlendMode::HardLight, "hard-light"},
                     {ir::BlendMode::SoftLight, "soft-light"},
                     {ir::BlendMode::Difference, "difference"},
                     {ir::BlendMode::Exclusion, "exclusion"},
                     {ir::BlendMode::Hue, "hue"},
                     {ir::BlendMode::Saturation, "saturation"},
                     {ir::BlendMode::Color, "color"},
                     {ir::BlendMode::Luminosity, "luminosity"},
                     {ir::BlendMode::Add, "add"},
                 });

inline constexpr auto kMaskMethodSpec = toon::make_enum_spec<ir::MaskMethod>(
    "MaskMethod", {
                      {ir::MaskMethod::Alpha, "alpha"},
                      {ir::MaskMethod::InvAlpha, "inv-alpha"},
                      {ir::MaskMethod::Luma, "luma"},
                      {ir::MaskMethod::InvLuma, "inv-luma"},
                      {ir::MaskMethod::Add, "add"},
                      {ir::MaskMethod::Subtract, "subtract"},
                      {ir::MaskMethod::Intersect, "intersect"},
                      {ir::MaskMethod::Difference, "difference"},
                      {ir::MaskMethod::Lighten, "lighten"},
                      {ir::MaskMethod::Darken, "darken"},
                  });

inline constexpr auto kBlurDirectionSpec = toon::make_enum_spec<ir::BlurDirection>(
    "BlurDirection", {
                         {ir::BlurDirection::Both, "both"},
                         {ir::BlurDirection::Horizontal, "horizontal"},
                         {ir::BlurDirection::Vertical, "vertical"},
                     });

inline constexpr auto kGrainBlendSpec = toon::make_enum_spec<ir::GrainBlend>(
    "GrainBlend", {
                      {ir::GrainBlend::Overlay, "overlay"},
                      {ir::GrainBlend::SoftLight, "soft-light"},
                      {ir::GrainBlend::Multiply, "multiply"},
                  });

inline constexpr auto kGradientSpreadSpec = toon::make_enum_spec<ir::GradientSpread>(
    "GradientSpread", {
                          {ir::GradientSpread::Pad, "pad"},
                          {ir::GradientSpread::Reflect, "reflect"},
                          {ir::GradientSpread::Repeat, "repeat"},
                      });

inline constexpr auto kMeshInterpolationSpec = toon::make_enum_spec<ir::MeshInterpolation>(
    "MeshInterpolation", {
                             {ir::MeshInterpolation::Smooth, "smooth"},
                             {ir::MeshInterpolation::Linear, "linear"},
                         });

inline constexpr auto kImageFitSpec = toon::make_enum_spec<ir::ImageFit>(
    "ImageFit", {
                    {ir::ImageFit::Contain, "contain"},
                    {ir::ImageFit::Cover, "cover"},
                    {ir::ImageFit::Stretch, "stretch"},
                });

inline constexpr auto kImageFilterSpec = toon::make_enum_spec<ir::ImageFilter>(
    "ImageFilter", {
                       {ir::ImageFilter::Bilinear, "bilinear"},
                       {ir::ImageFilter::Nearest, "nearest"},
                   });

inline constexpr auto kHalftoneShapeSpec = toon::make_enum_spec<ir::HalftoneShape>(
    "HalftoneShape", {
                         {ir::HalftoneShape::Circle, "circle"},
                         {ir::HalftoneShape::Diamond, "diamond"},
                         {ir::HalftoneShape::Square, "square"},
                     });

inline constexpr auto kHalftoneFadeModeSpec = toon::make_enum_spec<ir::HalftoneFadeMode>(
    "HalftoneFadeMode", {
                            {ir::HalftoneFadeMode::Linear, "linear"},
                            {ir::HalftoneFadeMode::Radial, "radial"},
                        });

inline constexpr auto kFillRuleSpec = toon::make_enum_spec<ir::FillRule>(
    "FillRule", {
                    {ir::FillRule::NonZero, "nonzero"},
                    {ir::FillRule::EvenOdd, "evenodd"},
                });

inline constexpr auto kTextAlignSpec = toon::make_enum_spec<ir::TextAlign>(
    "TextAlign", {
                     {ir::TextAlign::Left, "left"},
                     {ir::TextAlign::Center, "center"},
                     {ir::TextAlign::Right, "right"},
                 });

inline constexpr auto kTextWrapModeSpec = toon::make_enum_spec<ir::TextWrapMode>(
    "TextWrap", {
                    {ir::TextWrapMode::None, "none"},
                    {ir::TextWrapMode::Word, "word"},
                    {ir::TextWrapMode::Character, "character"},
                    {ir::TextWrapMode::Smart, "smart"},
                    {ir::TextWrapMode::Ellipsis, "ellipsis"},
                });

inline constexpr auto kTextPathSideSpec = toon::make_enum_spec<ir::TextPathSide>(
    "TextPathSide", {
                        {ir::TextPathSide::Left, "left"},
                        {ir::TextPathSide::Right, "right"},
                    });

// TextPathOverflow::Auto is an internal sentinel (defaults to clip/wrap by path closure).
inline constexpr auto kTextPathOverflowSpec = toon::make_enum_spec<ir::TextPathOverflow>(
    "TextPathOverflow", {
                            {ir::TextPathOverflow::Clip, "clip"},
                            {ir::TextPathOverflow::Wrap, "wrap"},
                            {ir::TextPathOverflow::Extend, "extend"},
                        });

inline constexpr auto kTextBaselineSpec = toon::make_enum_spec<ir::TextBaseline>(
    "TextBaseline", {
                        {ir::TextBaseline::Alphabetic, "alphabetic"},
                        {ir::TextBaseline::Middle, "middle"},
                        {ir::TextBaseline::Top, "top"},
                        {ir::TextBaseline::Bottom, "bottom"},
                    });

inline constexpr auto kTextBoxModeSpec = toon::make_enum_spec<ir::TextBoxMode>(
    "TextBox", {
                   {ir::TextBoxMode::Cap, "cap"},
                   {ir::TextBoxMode::Ascent, "ascent"},
                   {ir::TextBoxMode::Tight, "tight"},
               });

inline constexpr auto kStrokeOrderSpec = toon::make_enum_spec<ir::StrokeOrder>(
    "StrokeOrder", {
                       {ir::StrokeOrder::Over, "over"},
                       {ir::StrokeOrder::Under, "under"},
                   });

inline constexpr auto kStrokeAlignSpec = toon::make_enum_spec<ir::StrokeAlign>(
    "StrokeAlign", {
                       {ir::StrokeAlign::Center, "center"},
                       {ir::StrokeAlign::Inside, "inside"},
                       {ir::StrokeAlign::Outside, "outside"},
                       {ir::StrokeAlign::Left, "left"},
                       {ir::StrokeAlign::Right, "right"},
                   });

inline constexpr auto kBrushTypeSpec = toon::make_enum_spec<ir::BrushType>(
    "BrushType", {
                     {ir::BrushType::WidthProfile, "width_profile"},
                     {ir::BrushType::Calligraphic, "calligraphic"},
                     {ir::BrushType::ArtBrush, "art_brush"},
                 });

inline constexpr auto kBrushMediumSpec = toon::make_enum_spec<ir::BrushMedium>(
    "BrushMedium", {
                       {ir::BrushMedium::Ink, "ink"},
                       {ir::BrushMedium::Pen, "pen"},
                       {ir::BrushMedium::Marker, "marker"},
                       {ir::BrushMedium::Pencil, "pencil"},
                       {ir::BrushMedium::Charcoal, "charcoal"},
                       {ir::BrushMedium::Paint, "paint"},
                       {ir::BrushMedium::Pastel, "pastel"},
                       {ir::BrushMedium::Geometric, "geometric"},
                   });

inline constexpr auto kBrushInterpolationSpec = toon::make_enum_spec<ir::BrushInterpolation>(
    "BrushInterpolation", {
                              {ir::BrushInterpolation::Smooth, "smooth"},
                              {ir::BrushInterpolation::Linear, "linear"},
                          });

inline constexpr auto kArtBrushBodyModeSpec = toon::make_enum_spec<ir::ArtBrushBodyMode>(
    "ArtBrushBodyMode", {
                            {ir::ArtBrushBodyMode::Stretch, "stretch"},
                            {ir::ArtBrushBodyMode::Repeat, "repeat"},
                        });

inline constexpr auto kPathCurveModeSpec = toon::make_enum_spec<ir::PathCurveMode>(
    "PathCurveMode", {
                         {ir::PathCurveMode::Smooth, "smooth"},
                         {ir::PathCurveMode::Polyline, "polyline"},
                     });

inline constexpr auto kPatternModeSpec = toon::make_enum_spec<ir::PatternMode>(
    "PatternMode", {
                       {ir::PatternMode::Linear, "linear"},
                       {ir::PatternMode::Polar, "polar"},
                       {ir::PatternMode::Grid, "grid"},
                       {ir::PatternMode::Path, "path"},
                       {ir::PatternMode::Items, "items"},
                   });

inline constexpr auto kDeformAnchorSpec = toon::make_enum_spec<ir::DeformAnchor>(
    "DeformAnchor", {
                        {ir::DeformAnchor::Start, "start"},
                        {ir::DeformAnchor::Center, "center"},
                        {ir::DeformAnchor::End, "end"},
                    });

inline constexpr auto kDeformAxisSpec = toon::make_enum_spec<ir::DeformAxis>(
    "DeformAxis", {
                      {ir::DeformAxis::X, "x"},
                      {ir::DeformAxis::Y, "y"},
                      {ir::DeformAxis::Normal, "normal"},
                  });

inline constexpr auto kDeformAxisXYSpec = toon::make_enum_spec<ir::DeformAxis>(
    "DeformAxis", {
                      {ir::DeformAxis::X, "x"},
                      {ir::DeformAxis::Y, "y"},
                  });

inline constexpr auto kDeformFadeSpec = toon::make_enum_spec<ir::DeformFade>(
    "DeformFade", {
                      {ir::DeformFade::None, "none"},
                      {ir::DeformFade::Start, "start"},
                      {ir::DeformFade::End, "end"},
                      {ir::DeformFade::Both, "both"},
                  });

inline constexpr auto kDeformInterpolationSpec = toon::make_enum_spec<ir::DeformInterpolation>(
    "DeformInterpolation", {
                               {ir::DeformInterpolation::Smooth, "smooth"},
                               {ir::DeformInterpolation::Linear, "linear"},
                           });

inline constexpr auto kFontSourceSpec = toon::make_enum_spec<ir::FontSource>(
    "FontSource", {
                      {ir::FontSource::File, "file"},
                      {ir::FontSource::System, "system"},
                  });

} // namespace codlustrator::schema
