#include "expr/evaluator.h"

#include <cmath>
#include <doctest.h>

using namespace codelustrator;
using namespace codelustrator::expr;

TEST_CASE("expr converts physical units, percentages, fractions, and mixed arithmetic") {
    ExprContext ctx;
    ctx.dpi = 96.0;
    ctx.ref_w = 600.0;
    ctx.ref_h = 800.0;
    ctx.artboard_w = 600.0;
    ctx.artboard_h = 800.0;
    ctx.axis = Axis::Horizontal;

    SourceSpan sp{"test.toon", 1, 1, 1};

    CHECK(eval_length_px("1in", sp, ctx).value() == doctest::Approx(96.0));
    CHECK(eval_length_px("148mm", sp, ctx).value() == doctest::Approx(148.0 * 96.0 / 25.4));
    CHECK(eval_length_px("2.54cm", sp, ctx).value() == doctest::Approx(96.0));
    CHECK(eval_length_px("72pt", sp, ctx).value() == doctest::Approx(96.0));
    CHECK(eval_length_px("50%", sp, ctx).value() == doctest::Approx(300.0));
    CHECK(eval_length_px("50% - 16px", sp, ctx).value() == doctest::Approx(284.0));
    CHECK(eval_length_px("100% / 3", sp, ctx).value() == doctest::Approx(200.0));
    CHECK(eval_length_px("2 / 5 * $artboard.w", sp, ctx).value() == doctest::Approx(240.0));

    ctx.axis = Axis::Vertical;
    CHECK(eval_length_px("50%", sp, ctx).value() == doctest::Approx(400.0));

    ctx.axis = Axis::Diagonal;
    const double expected_diag = std::sqrt(600.0 * 600.0 + 800.0 * 800.0) / std::sqrt(2.0);
    CHECK(eval_length_px("100%", sp, ctx).value() == doctest::Approx(expected_diag));

    // Angles
    CHECK(eval_angle_deg("-8deg", sp, ctx).value() == doctest::Approx(-8.0));
    CHECK(eval_angle_deg("3.141592653589793rad", sp, ctx).value() == doctest::Approx(180.0));
}

TEST_CASE("expr enforces allow_percent=false and type/division errors") {
    ExprContext ctx;
    ctx.allow_percent = false;
    SourceSpan sp{"ab.toon", 5, 3, 4};

    auto pct = eval_length_px("50%", sp, ctx);
    CHECK_FALSE(pct.ok());
    CHECK(pct.diagnostics().items()[0].code == "E305");

    ctx.allow_percent = true;
    auto bad_mul = eval_expression("10px * 20px", sp, ctx);
    CHECK_FALSE(bad_mul.ok());
    CHECK(bad_mul.diagnostics().items()[0].code == "E302");

    auto bad_add = eval_expression("10px + #ff0000", sp, ctx);
    CHECK_FALSE(bad_add.ok());
    CHECK(bad_add.diagnostics().items()[0].code == "E302");

    auto div0 = eval_expression("100px / 0", sp, ctx);
    CHECK_FALSE(div0.ok());
    CHECK(div0.diagnostics().items()[0].code == "E303");
}

TEST_CASE("expr evaluates math, color functions, and string interpolation") {
    ExprContext ctx;
    ctx.lookup_var = [](std::string_view name) -> std::optional<ExprValue> {
        if (name == "title") return ExprValue::string("JAZZ");
        if (name == "year") return ExprValue::number(2026.0);
        if (name == "primary") return ExprValue::color(ColorValue{0, 229, 255, 255});
        return std::nullopt;
    };
    SourceSpan sp{"fn.toon", 1, 1, 1};

    CHECK(eval_expression("clamp(15, 0, 10)", sp, ctx).value().as_number() == doctest::Approx(10.0));
    CHECK(eval_expression("lerp(10px, 30px, 0.25)", sp, ctx).value().as_length().amount ==
          doctest::Approx(15.0));

    auto a_col = eval_color("alpha($primary, 0.5)", sp, ctx);
    REQUIRE(a_col.ok());
    CHECK(a_col.value().r == 0);
    CHECK(a_col.value().g == 229);
    CHECK(a_col.value().b == 255);
    CHECK(a_col.value().a == 128);

    auto mixed = eval_color("mix(#000000, #ffffff, 50%)", sp, ctx);
    REQUIRE(mixed.ok());
    CHECK(mixed.value().r == 128);
    CHECK(mixed.value().g == 128);
    CHECK(mixed.value().b == 128);

    auto dark = eval_color("darken(#808080, 20%)", sp, ctx);
    REQUIRE(dark.ok());
    CHECK(dark.value().r < 128);

    auto light = eval_color("lighten(#808080, 20%)", sp, ctx);
    REQUIRE(light.ok());
    CHECK(light.value().r > 128);

    auto interp = eval_interpolated_string("${title} LIVE ${year}", sp, ctx);
    REQUIRE(interp.ok());
    CHECK(interp.value() == "JAZZ LIVE 2026");
}
