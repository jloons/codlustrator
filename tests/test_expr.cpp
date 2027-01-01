#include "expr/evaluator.h"

#include <cmath>
#include <doctest.h>

using namespace codlustrator;
using namespace codlustrator::expr;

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

TEST_CASE("Expression evaluator supports trig functions, sqrt, pow, atan2, and pi") {
    ExprContext ctx;
    ctx.dpi = 96.0;
    ctx.ref_w = 400.0;
    ctx.ref_h = 300.0;

    auto r_pi = eval_expression("pi", {}, ctx);
    REQUIRE(r_pi.ok());
    CHECK(r_pi.value().as_number() == doctest::Approx(3.1415926535).epsilon(1e-6));

    auto r_sin = eval_expression("sin(90deg)", {}, ctx);
    REQUIRE(r_sin.ok());
    CHECK(r_sin.value().as_number() == doctest::Approx(1.0).epsilon(1e-6));

    auto r_cos = eval_expression("cos(pi)", {}, ctx);
    REQUIRE(r_cos.ok());
    CHECK(r_cos.value().as_number() == doctest::Approx(-1.0).epsilon(1e-6));

    auto r_tan = eval_expression("tan(45deg)", {}, ctx);
    REQUIRE(r_tan.ok());
    CHECK(r_tan.value().as_number() == doctest::Approx(1.0).epsilon(1e-6));

    auto r_sqrt = eval_expression("sqrt(16)", {}, ctx);
    REQUIRE(r_sqrt.ok());
    CHECK(r_sqrt.value().as_number() == doctest::Approx(4.0));

    auto r_pow = eval_expression("pow(2, 5)", {}, ctx);
    REQUIRE(r_pow.ok());
    CHECK(r_pow.value().as_number() == doctest::Approx(32.0));

    auto r_atan2 = eval_angle_deg("atan2(10px, 10px)", {}, ctx);
    REQUIRE(r_atan2.ok());
    CHECK(r_atan2.value() == doctest::Approx(45.0).epsilon(1e-6));

    auto r_chained = eval_expression("sin(atan2(1, 0))", {}, ctx);
    REQUIRE(r_chained.ok());
    CHECK(r_chained.value().as_number() == doctest::Approx(1.0).epsilon(1e-6));

    auto r_neg_sqrt = eval_expression("sqrt(-4)", {}, ctx);
    CHECK_FALSE(r_neg_sqrt.ok());
    CHECK(r_neg_sqrt.diagnostics().items()[0].code == "E303");
}

TEST_CASE("Expr: read-only $time and $progress variables") {
    ExprContext ctx;
    ctx.time_sec = 1.5;
    ctx.progress = 0.25;

    auto r_t = eval_expression("$time * 2", {}, ctx);
    REQUIRE(r_t.ok());
    CHECK(r_t.value().as_number() == doctest::Approx(3.0));

    auto r_p = eval_expression("sin($progress * 2 * pi)", {}, ctx);
    REQUIRE(r_p.ok());
    CHECK(r_p.value().as_number() == doctest::Approx(1.0).epsilon(1e-6));

    auto r_len = eval_length_px("10px + $progress * 40px", {}, ctx);
    REQUIRE(r_len.ok());
    CHECK(r_len.value() == doctest::Approx(20.0));
}

TEST_CASE("Expr: strip_length_unit interpolation and descriptive E302 hints") {
    ExprContext ctx;
    ctx.lookup_var = [](std::string_view name) -> std::optional<ExprValue> {
        if (name == "r") return ExprValue::length(100.0, LengthUnit::Px);
        return std::nullopt;
    };

    auto with_unit = eval_interpolated_string("M ${$r} 0", {}, ctx);
    REQUIRE(with_unit.ok());
    CHECK(with_unit.value() == "M 100px 0");

    auto no_unit = eval_interpolated_string("M ${$r} 0", {}, ctx, true);
    REQUIRE(no_unit.ok());
    CHECK(no_unit.value() == "M 100 0");

    auto bad_zero = eval_expression("0 - $r", {}, ctx);
    CHECK_FALSE(bad_zero.ok());
    REQUIRE_FALSE(bad_zero.diagnostics().items().empty());
    CHECK(bad_zero.diagnostics().items()[0].code == "E302");
    CHECK(bad_zero.diagnostics().items()[0].message.find("Number") != std::string::npos);
    CHECK(bad_zero.diagnostics().items()[0].message.find("Length") != std::string::npos);
    CHECK(bad_zero.diagnostics().items()[0].message.find("0px") != std::string::npos);
}
