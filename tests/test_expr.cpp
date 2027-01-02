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

    // Stage 21 (FR-017): exact numeric literal 0 acts as additive identity with Length and Angle.
    auto zero_sub_len = eval_expression("0 - $r", {}, ctx);
    REQUIRE(zero_sub_len.ok());
    CHECK(zero_sub_len.value().is_length());
    CHECK(zero_sub_len.value().as_length().amount == doctest::Approx(-100.0));

    auto path_zero = eval_interpolated_string("M ${0 - $r * 0.5} 0", {}, ctx, true);
    REQUIRE(path_zero.ok());
    CHECK(path_zero.value() == "M -50 0");

    // Non-literal Number variable holding 0 still rejects with E302 + helpful 0px hint.
    ExprContext ctx_var = ctx;
    ctx_var.lookup_var = [](std::string_view name) -> std::optional<ExprValue> {
        if (name == "r") return ExprValue::length(100.0, LengthUnit::Px);
        if (name == "zero_var") return ExprValue::number(0.0);
        return std::nullopt;
    };
    auto bad_zero = eval_expression("$zero_var - $r", {}, ctx_var);
    CHECK_FALSE(bad_zero.ok());
    REQUIRE_FALSE(bad_zero.diagnostics().items().empty());
    CHECK(bad_zero.diagnostics().items()[0].code == "E302");
    CHECK(bad_zero.diagnostics().items()[0].message.find("Number") != std::string::npos);
    CHECK(bad_zero.diagnostics().items()[0].message.find("Length") != std::string::npos);
    CHECK(bad_zero.diagnostics().items()[0].message.find("0px") != std::string::npos);
}

TEST_CASE("Expr Stage 21: modulo %, comparisons, if(), choose(), and literal-0 identity") {
    ExprContext ctx;
    ctx.dpi = 96.0;
    ctx.ref_w = 400.0;
    ctx.ref_h = 200.0;
    ctx.lookup_var = [](std::string_view name) -> std::optional<ExprValue> {
        if (name == "i") return ExprValue::number(5.0);
        if (name == "rx") return ExprValue::length(40.0, LengthUnit::Px);
        if (name == "ang") return ExprValue::angle(30.0);
        if (name == "z") return ExprValue::number(0.0);
        if (name == "c0") return ExprValue::color(ColorValue{255, 0, 0, 255});
        if (name == "c1") return ExprValue::color(ColorValue{0, 255, 0, 255});
        if (name == "c2") return ExprValue::color(ColorValue{0, 0, 255, 255});
        return std::nullopt;
    };
    SourceSpan sp{"s21.toon", 1, 1, 1};

    // Modulo operator and % unit disambiguation
    CHECK(eval_expression("10 % 3", sp, ctx).value().as_number() == doctest::Approx(1.0));
    CHECK(eval_expression("$i % 4", sp, ctx).value().as_number() == doctest::Approx(1.0));
    CHECK(eval_expression("10%3", sp, ctx).value().as_number() == doctest::Approx(1.0));
    CHECK(eval_expression("-7.5 % 2", sp, ctx).value().as_number() == doctest::Approx(-1.5));
    CHECK(eval_expression("1 + 5 % 3 * 2", sp, ctx).value().as_number() == doctest::Approx(5.0));
    CHECK(eval_length_px("50%", sp, ctx).value() == doctest::Approx(200.0));
    CHECK(eval_length_px("50%-10px", sp, ctx).value() == doctest::Approx(190.0));
    CHECK(eval_length_px("100%/4", sp, ctx).value() == doctest::Approx(100.0));

    auto mod_zero = eval_expression("10 % 0", sp, ctx);
    CHECK_FALSE(mod_zero.ok());
    CHECK(mod_zero.diagnostics().items()[0].code == "E303");

    auto mod_len = eval_expression("10px % 3", sp, ctx);
    CHECK_FALSE(mod_len.ok());
    CHECK(mod_len.diagnostics().items()[0].code == "E302");

    // Comparison operators across types
    CHECK(eval_expression("1in == 96px", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("50% > 100px", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("50%==200px", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("180deg == 3.141592653589793rad", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("30deg < 45deg", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("30deg <= 30deg", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("5 != 4", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("5 >= 5", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("\"abc\" < \"abd\"", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("true == true", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("false < true", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("$c0 == #ff0000", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("$c0 != $c1", sp, ctx).value().as_bool() == true);
    CHECK(eval_expression("2 + 3 == 5", sp, ctx).value().as_bool() == true);

    CHECK(eval_expression("10px < 5", sp, ctx).diagnostics().items()[0].code == "E302");
    CHECK(eval_expression("10px == 0", sp, ctx).diagnostics().items()[0].code == "E302");
    CHECK(eval_expression("$c0 < $c1", sp, ctx).diagnostics().items()[0].code == "E302");
    CHECK(eval_expression("5 = 5", sp, ctx).diagnostics().items()[0].code == "E300");
    CHECK(eval_expression("!true", sp, ctx).diagnostics().items()[0].code == "E300");

    // if(cond, then_val, else_val)
    CHECK(eval_expression("if(true, 10px, 20px)", sp, ctx).value().as_length().amount ==
          doctest::Approx(10.0));
    CHECK(eval_expression("if(false, 10px, 20px)", sp, ctx).value().as_length().amount ==
          doctest::Approx(20.0));
    CHECK(eval_expression("if($i % 2 == 1, $c0, $c1)", sp, ctx).value().as_color() ==
          ColorValue{255, 0, 0, 255});
    CHECK(eval_expression("if(0, \"a\", \"b\")", sp, ctx).value().as_string() == "b");
    CHECK(eval_expression("if(2, \"a\", \"b\")", sp, ctx).value().as_string() == "a");
    CHECK(eval_expression("if(true, 1)", sp, ctx).diagnostics().items()[0].code == "E304");
    CHECK(eval_expression("if(\"yes\", 1, 2)", sp, ctx).diagnostics().items()[0].code == "E302");
    CHECK(eval_expression("if(true, 1, 1 / 0)", sp, ctx).diagnostics().items()[0].code == "E303");

    // choose(index, v0, v1, ...)
    CHECK(eval_expression("choose($i, $c0, $c1, $c2)", sp, ctx).value().as_color() ==
          ColorValue{0, 0, 255, 255});
    CHECK(eval_expression("choose(-1, 10, 20, 30)", sp, ctx).value().as_number() ==
          doctest::Approx(30.0));
    CHECK(eval_expression("choose(-4, 10, 20, 30)", sp, ctx).value().as_number() ==
          doctest::Approx(30.0));
    CHECK(eval_expression("choose(1.9, 10, 20, 30)", sp, ctx).value().as_number() ==
          doctest::Approx(20.0));
    CHECK(eval_expression("choose(0, 10)", sp, ctx).diagnostics().items()[0].code == "E304");
    CHECK(eval_expression("choose(true, 10, 20)", sp, ctx).diagnostics().items()[0].code == "E302");

    // Literal-0 additive identity with Length and Angle
    CHECK(eval_length_px("0 - $rx", sp, ctx).value() == doctest::Approx(-40.0));
    CHECK(eval_length_px("0 + $rx", sp, ctx).value() == doctest::Approx(40.0));
    CHECK(eval_length_px("$rx + 0", sp, ctx).value() == doctest::Approx(40.0));
    CHECK(eval_length_px("$rx - 0", sp, ctx).value() == doctest::Approx(40.0));
    CHECK(eval_length_px("(0) - $rx", sp, ctx).value() == doctest::Approx(-40.0));
    CHECK(eval_angle_deg("0 - $ang", sp, ctx).value() == doctest::Approx(-30.0));
    CHECK(eval_angle_deg("$ang + 0", sp, ctx).value() == doctest::Approx(30.0));
    CHECK(eval_expression("$z + $rx", sp, ctx).diagnostics().items()[0].code == "E302");
    CHECK(eval_expression("1 + $rx", sp, ctx).diagnostics().items()[0].code == "E302");
    CHECK(eval_expression("0 - $rx", sp, ctx).ok());
}

TEST_CASE("Stage 22: font-relative em length unit and E305 outside font context") {
    SourceSpan sp{"s22.toon", 1, 1, 1};
    ExprContext no_em;
    auto bad = eval_length_px("1.25em", sp, no_em);
    CHECK_FALSE(bad.ok());
    CHECK(bad.diagnostics().items()[0].code == "E305");
    auto bad_expr = eval_expression("1.25em", sp, no_em);
    CHECK_FALSE(bad_expr.ok());
    CHECK(bad_expr.diagnostics().items()[0].code == "E305");

    ExprContext with_em;
    with_em.em_px = 20.0;
    CHECK(eval_length_px("1.25em", sp, with_em).value() == doctest::Approx(25.0));
    CHECK(eval_length_px("1.25em + 4px", sp, with_em).value() == doctest::Approx(29.0));
    CHECK(eval_expression("1.5em", sp, with_em).value().is_length());
}

TEST_CASE("v0.3.1: expr hints for ${...} wrapper and non-zero unit mismatches") {
    SourceSpan sp{"v031.toon", 1, 1, 1};
    ExprContext ctx;

    auto bad_interp = eval_expression("${100px * 2}", sp, ctx);
    CHECK_FALSE(bad_interp.ok());
    CHECK(bad_interp.diagnostics().items()[0].code == "E300");
    CHECK(bad_interp.diagnostics().items()[0].message.find("${") != std::string::npos);

    auto bad_len = eval_expression("100px - 6", sp, ctx);
    CHECK_FALSE(bad_len.ok());
    CHECK(bad_len.diagnostics().items()[0].code == "E302");
    CHECK(bad_len.diagnostics().items()[0].message.find("px") != std::string::npos);

    auto bad_ang = eval_expression("30deg + 15", sp, ctx);
    CHECK_FALSE(bad_ang.ok());
    CHECK(bad_ang.diagnostics().items()[0].code == "E302");
    CHECK(bad_ang.diagnostics().items()[0].message.find("deg") != std::string::npos);
}
