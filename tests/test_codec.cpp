#include "common/diagnostics.h"
#include "expr/evaluator.h"
#include "toon/codec.h"
#include "toon/parser.h"

#include <doctest.h>
#include <optional>
#include <string>

using namespace codlustrator;

namespace {

enum class TestMode {
    Fast,
    Smooth,
    Exact,
};

constexpr auto kTestModeSpec = toon::make_enum_spec<TestMode>("TestMode", {
    {TestMode::Fast, "fast"},
    {TestMode::Smooth, "smooth"},
    {TestMode::Exact, "exact"},
});

struct TestItem {
    std::string label;
    int count = 0;
    TestMode mode = TestMode::Fast;
    std::optional<int> x;
    std::optional<int> y;
    std::optional<std::string> note;
};

struct TestCtx {
    int multiplier = 1;
};

const toon::ObjectCodec<TestItem, TestCtx>& test_item_codec() {
    static const auto kShared = [] {
        toon::ObjectCodec<TestItem, TestCtx> c("shared");
        c.field("label", &TestItem::label,
                [](const toon::DocNode& n, TestCtx&, Diagnostics&) { return n.as_string(); },
                "String", true, false, "Display label");
        return c.bindings();
    }();

    static const auto codec = [] {
        toon::ObjectCodec<TestItem, TestCtx> c("test item");
        c.missing_error_code("E211")
            .hint_fn([](std::string_view key, const toon::ObjectSchema&) -> std::string {
                if (key == "name") return "did you mean 'label'?";
                return {};
            })
            .tag("type", "item", "'item'")
            .include_fields(kShared)
            .field("count", &TestItem::count,
                   [](const toon::DocNode& n, TestCtx& ctx, Diagnostics&) {
                       return static_cast<int>(n.as_int()) * ctx.multiplier;
                   },
                   "Int", false, true)
            .enum_field("mode", &TestItem::mode, kTestModeSpec, "E221", false, "Execution mode")
            .vec2_field("pos", &TestItem::x, &TestItem::y,
                        [](const toon::DocNode& n, std::string_view, std::optional<int>& ox,
                           std::optional<int>& oy, TestCtx&, Diagnostics& d) {
                            if (!n.is_array() || n.as_array().size() != 2) {
                                d.add_error("E221", "pos must be [x, y]", n.span);
                                return;
                            }
                            ox = static_cast<int>(n.as_array()[0].as_int());
                            oy = static_cast<int>(n.as_array()[1].as_int());
                        },
                        "Vec2", false, false)
            .field("note", &TestItem::note,
                   [](const toon::DocNode& n, TestCtx&, Diagnostics&) {
                       return std::optional<std::string>(n.as_string());
                   },
                   "String")
            .validate([](const toon::DocNode& obj, TestItem& out, TestCtx&, Diagnostics& d) {
                if (out.count < 0) d.add_error("E221", "count must be >= 0", obj.span);
            });
        return c;
    }();
    return codec;
}

} // namespace

TEST_CASE("EnumSpec supports constexpr parse, name_of, pipe list, and diagnostics") {
    static_assert(kTestModeSpec.parse("smooth") == TestMode::Smooth);
    static_assert(!kTestModeSpec.parse("invalid").has_value());
    static_assert(kTestModeSpec.name_of(TestMode::Exact) == "exact");
    CHECK(kTestModeSpec.format_pipe_list() == "fast | smooth | exact");

    auto parsed = toon::parse_string("mode: bogus\n", "enum.toon");
    REQUIRE(parsed.ok());
    Diagnostics diags;
    const auto* mn = parsed.value().get("mode");
    REQUIRE(mn != nullptr);
    auto res = kTestModeSpec.decode(*mn, diags, "E221", "mode");
    CHECK_FALSE(res.has_value());
    REQUIRE(diags.has_errors());
    CHECK(diags.format_all().find("fast | smooth | exact") != std::string::npos);
}

TEST_CASE("ObjectCodec decodes fields, validates keys/required/hooks, and exposes schema") {
    const auto& codec = test_item_codec();
    const toon::ObjectSchema s = codec.schema();
    CHECK(s.context_name == "test item");
    CHECK(s.fields.size() == 6);
    const std::string md = toon::format_object_schema_table(s);
    CHECK(md.find("### `test item`") != std::string::npos);
    CHECK(md.find("| `label` | `String` | yes | no | Display label |") != std::string::npos);
    CHECK(md.find("| `count` | `Int` | no | yes | — |") != std::string::npos);

    auto doc = toon::parse_string("type: item\nlabel: alpha\ncount: 3\nmode: exact\npos: [10, 20]\n"
                                  "note: null\n",
                                  "ok.toon");
    REQUIRE(doc.ok());
    TestItem item;
    TestCtx ctx{2};
    Diagnostics diags;
    CHECK(codec.decode(doc.value(), item, ctx, diags, /*ignore_null_optional=*/true));
    CHECK(item.label == "alpha");
    CHECK(item.count == 6);
    CHECK(item.mode == TestMode::Exact);
    CHECK(item.x == 10);
    CHECK(item.y == 20);
    CHECK_FALSE(item.note.has_value());

    // Unknown key hint + missing required + custom validate hook
    auto bad = toon::parse_string("type: item\nname: oops\ncount: -1\n", "bad.toon");
    REQUIRE(bad.ok());
    TestItem bad_item;
    TestCtx ctx2{1};
    Diagnostics bad_diags;
    CHECK_FALSE(codec.decode(bad.value(), bad_item, ctx2, bad_diags));
    const std::string msg = bad_diags.format_all();
    CHECK(msg.find("E220") != std::string::npos);
    CHECK(msg.find("did you mean 'label'?") != std::string::npos);
    CHECK(msg.find("E211") != std::string::npos);
    CHECK(msg.find("count must be >= 0") != std::string::npos);
}

TEST_CASE("expr::all_expression_functions exposes canonical 23 functions") {
    const auto fns = expr::all_expression_functions();
    CHECK(fns.size() == 23);
    CHECK(fns.front() == "abs");
    CHECK(fns.back() == "mix");
}
