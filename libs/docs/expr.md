# Pure Typed Expression Engine (`libs/expr/`)

## Overview

`libs/expr/` (`libcodlustrator_expr.a`) implements a side-effect-free, exception-free (`-fno-exceptions`) typed expression evaluator for lengths, angles, colors, numbers, booleans, and `${...}` string interpolation.

## Supported Types (`libs/expr/value.h`)

- `Number` (`double`)
- `Length` (`px`, `mm`, `cm`, `in`, `pt`, `%`, `em`)
- `Angle` (`deg`, `rad`)
- `Color` (`RGBA` `uint8_t`, hex `#RGB`/`#RGBA`/`#RRGGBB`/`#RRGGBBAA`, `transparent`/`none`)
- `String`, `Bool`, `PaletteRef`

## Unit Resolution Rules

Physical units convert to canonical `px` using `ExprContext::dpi`:
- `1in = dpi px`, `1cm = dpi / 2.54 px`, `1mm = dpi / 25.4 px`, `1pt = dpi / 72.0 px`.

Relative `%` resolves according to `ExprContext::axis`:
- `Horizontal`: `%` of `ref_w`
- `Vertical`: `%` of `ref_h`
- `Diagonal`: `%` of `sqrt(ref_w^2 + ref_h^2) / sqrt(2)` (SVG convention)
- When `allow_percent == false` (root artboard dimensions), any `%` emits `E305`.
- Font-relative `em` resolves as `amount * ExprContext::em_px` (enabled in `line_height`, relative to resolved font `size`); using `em` when `em_px <= 0.0` emits `E305`.

## Operators & Literal-`0` Identity

- **Arithmetic:** `+`, `-`, `*`, `/`, `%` (binary modulo on `Number` via `std::fmod`, returning `E303` on zero; disambiguated from `LengthUnit::Percent` when immediately preceded by whitespace or followed by an operand start).
- **Comparisons:** `==`, `!=`, `<`, `<=`, `>`, `>=` on matching operand types (`Number`, `Length` in resolved `px`, `Angle`, `Bool`, `String`; plus `==`/`!=` on `Color`), returning `Bool`. Standalone `=` / `!` fail with `E300`.
- **Literal-`0` Additive Identity (`FR-017`):** Exact numeric literal `0` (not `Number` variables holding `0`) is accepted with `+`/`-` against `Length` (`0 - $rx` == `0px - $rx`) and `Angle` (`0 - $ang` == `0deg - $ang`).

## Built-In Variables & Pure Functions

- **Built-in constants & variables:** `pi`, `$artboard.w`, `$artboard.h`, `$parent.w`, `$parent.h`, `$time`, `$progress`, plus custom `$param` / `$palette.<color>` / `@palettes/<id>.<color>` callbacks.
- **Math functions:** `min`, `max`, `clamp`, `abs`, `round`, `floor`, `ceil`, `lerp`, `sin`, `cos`, `tan`, `sqrt`, `pow`, `atan2` (trig functions accept `deg`/`rad` angles or unitless radians; `atan2(y, x)` accepts two numbers or two lengths and returns an `Angle` in degrees).
- **Conditional & cyclic functions:** `if(cond, then_val, else_val)` (`Bool` or non-zero `Number` condition; both branches must resolve cleanly) and `choose(index, v0, v1, ...)` (at least 2 values; wraps `floor(index)` modulo value count, handling negative indices cleanly).
- **Color functions:** `rgb`, `rgba`, `hsl`, `alpha`, `darken`, `lighten`, `mix`.
- **String interpolation:** `eval_interpolated_string` expands `${title}` or `${expr}` inside strings.

## Error Codes (`E300`–`E305`)

| Code | Condition |
| --- | --- |
| `E300` | Expression syntax error, unknown unit, or unterminated string / `${...}` |
| `E301` | Unknown variable (`$...`) or resource reference (`@...`) |
| `E302` | Type or unit mismatch (e.g., `10px * 20px` or `10px + #ff0000`) |
| `E303` | Division or modulo by zero, or math domain error (e.g., `sqrt(-1)`, non-finite `pow`/`choose` index) |
| `E304` | Unknown function or wrong argument count |
| `E305` | Percentage unit `%` disallowed in context (e.g., root artboard) or `em` used outside a font-relative property |
