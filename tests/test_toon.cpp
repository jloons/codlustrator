#include "toon/formatter.h"
#include "toon/parser.h"

#include <doctest.h>

using namespace codlustrator;
using namespace codlustrator::toon;

TEST_CASE("TOON parses scalars, hex colors, URLs, and // comments without collision") {
    const char* src = R"(// Header comment
name: event-flyer
count: 42
ratio: 0.75
enabled: true
nothing: null
fill: #ff2e88 // inline comment after hex color
quoted_url: "https://example.com // not a comment"
repo: git:https://github.com/acme/icons.git@v1.0.0 // trailing comment
width: 148mm // A5 width
)";

    auto res = parse_string(src, "test.toon");
    REQUIRE(res.ok());
    const DocNode& root = res.value();
    REQUIRE(root.is_object());

    CHECK(root.get("name")->as_string() == "event-flyer");
    CHECK(root.get("count")->is_int());
    CHECK(root.get("count")->as_int() == 42);
    CHECK(root.get("ratio")->is_double());
    CHECK(root.get("ratio")->as_number() == doctest::Approx(0.75));
    CHECK(root.get("enabled")->as_bool() == true);
    CHECK(root.get("nothing")->is_null());
    CHECK(root.get("fill")->as_string() == "#ff2e88");
    CHECK(root.get("quoted_url")->as_string() == "https://example.com // not a comment");
    CHECK(root.get("repo")->as_string() == "git:https://github.com/acme/icons.git@v1.0.0");
    CHECK(root.get("width")->as_string() == "148mm");

    // Verify exact 1-based line:col spans.
    const DocField* fill_field = root.find_field("fill");
    REQUIRE(fill_field != nullptr);
    CHECK(fill_field->key_span.line == 7);
    CHECK(fill_field->key_span.col == 1);
    CHECK(fill_field->value.span.line == 7);
    CHECK(fill_field->value.span.col == 7);
}

TEST_CASE("TOON parses tabular arrays, quoted commas, inline arrays, and nested lists") {
    const char* src = R"(colors[2]{id,value,note}:
  bg,#0f1021,"dark, deep background"
  primary,#ff2e88,neon pink

tags[3]: alpha,beta,gamma

anchors:
  socket: [92%, 14%]
  offset: [0px, -12mm]

deps:
  // intentionally empty with comments

nodes:
  - id: shape_a
    type: path
    commands[2]{op,x1,y1,x2,y2,x,y}:
      M,0,0,0,0,0,0
      L,0,0,0,0,100,50
  - id: shape_b
    type: rect
    width: 50%
    height: 20px
)";

    auto res = parse_string(src, "scene.toon");
    REQUIRE(res.ok());
    const DocNode& root = res.value();

    const DocNode* colors = root.get("colors");
    REQUIRE(colors != nullptr);
    REQUIRE(colors->is_array());
    REQUIRE(colors->as_array().size() == 2);
    CHECK(colors->as_array()[0].get("id")->as_string() == "bg");
    CHECK(colors->as_array()[0].get("value")->as_string() == "#0f1021");
    CHECK(colors->as_array()[0].get("note")->as_string() == "dark, deep background");
    CHECK(colors->as_array()[0].get("value")->span.line == 2);
    CHECK(colors->as_array()[0].get("value")->span.col == 6);

    const DocNode* tags = root.get("tags");
    REQUIRE(tags != nullptr);
    REQUIRE(tags->as_array().size() == 3);
    CHECK(tags->as_array()[1].as_string() == "beta");

    const DocNode* socket = root.get("anchors")->get("socket");
    REQUIRE(socket != nullptr);
    REQUIRE(socket->is_array());
    REQUIRE(socket->as_array().size() == 2);
    CHECK(socket->as_array()[0].as_string() == "92%");
    CHECK(socket->as_array()[1].as_string() == "14%");

    const DocNode* deps = root.get("deps");
    REQUIRE(deps != nullptr);
    CHECK(deps->is_object());
    CHECK(deps->as_object().empty());

    const DocNode* nodes = root.get("nodes");
    REQUIRE(nodes != nullptr);
    REQUIRE(nodes->as_array().size() == 2);
    const DocNode& n0 = nodes->as_array()[0];
    CHECK(n0.get("id")->as_string() == "shape_a");
    REQUIRE(n0.get("commands")->as_array().size() == 2);
    CHECK(n0.get("commands")->as_array()[1].get("x")->as_int() == 100);
    CHECK(n0.get("commands")->as_array()[1].get("y")->as_int() == 50);
}

TEST_CASE("TOON rejects tabs, duplicate keys, row/column mismatches, and bad escapes") {
    SUBCASE("tabs in indentation") {
        auto res = parse_string("a:\n\tb: 1\n", "tabs.toon");
        CHECK_FALSE(res.ok());
        REQUIRE(res.diagnostics().error_count() >= 1);
        CHECK(res.diagnostics().items()[0].code == "E101");
        CHECK(res.diagnostics().items()[0].span.line == 2);
    }

    SUBCASE("duplicate key emits note pointing to first definition") {
        auto res = parse_string("x: 1\ny: 2\nx: 3\n", "dup.toon");
        CHECK_FALSE(res.ok());
        REQUIRE(res.diagnostics().error_count() == 1);
        const auto& d = res.diagnostics().items()[0];
        CHECK(d.code == "E103");
        CHECK(d.span.line == 3);
        REQUIRE(d.notes.size() == 1);
        CHECK(d.notes[0].span.line == 1);
    }

    SUBCASE("table row count mismatch") {
        const char* src = "colors[3]{id,value}:\n  bg,#000000\n  fg,#ffffff\n";
        auto res = parse_string(src, "rows.toon");
        CHECK_FALSE(res.ok());
        REQUIRE(res.diagnostics().error_count() == 1);
        CHECK(res.diagnostics().items()[0].code == "E105");
    }

    SUBCASE("table column count mismatch") {
        const char* src = "colors[1]{id,value}:\n  bg,#000000,extra\n";
        auto res = parse_string(src, "cols.toon");
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().has_errors());
        CHECK(res.diagnostics().items()[0].code == "E106");
        CHECK(res.diagnostics().items()[0].span.line == 2);
    }

    SUBCASE("unterminated inline array and invalid escape") {
        auto r1 = parse_string("a: [1, 2\n", "arr.toon");
        CHECK_FALSE(r1.ok());
        CHECK(r1.diagnostics().items()[0].code == "E104");

        auto r2 = parse_string("s: \"bad\\q\"\n", "esc.toon");
        CHECK_FALSE(r2.ok());
        CHECK(r2.diagnostics().items()[0].code == "E107");
    }

    SUBCASE("missing file returns E100") {
        auto res = parse_file("/nonexistent/path/does_not_exist.toon");
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().items()[0].code == "E100");
    }
}

TEST_CASE("TOON parser supports inline objects { k: v } and rejects malformed ones") {
    SUBCASE("simple, empty, nested arrays, function calls, and nested objects") {
        const std::string src = R"(stroke: { color: rgba(255, 0, 0, 0.5), width: 2px, cap: round }
anchors: { neck: [50%, 10%], tail: [90%, 85%] }
empty: {}
nested: { outer: { inner: true, "quoted.key": 42 } }
)";
        auto res = parse_string(src, "inline_obj.toon");
        INFO(res.diagnostics().format_all());
        REQUIRE(res.ok());

        const auto* stroke = res.value().get("stroke");
        REQUIRE(stroke != nullptr);
        REQUIRE(stroke->is_object());
        REQUIRE(stroke->get("color") != nullptr);
        CHECK(stroke->get("color")->as_string() == "rgba(255, 0, 0, 0.5)");
        CHECK(stroke->get("width")->as_string() == "2px");
        CHECK(stroke->get("cap")->as_string() == "round");

        const auto* anchors = res.value().get("anchors");
        REQUIRE(anchors != nullptr);
        REQUIRE(anchors->is_object());
        REQUIRE(anchors->get("neck") != nullptr);
        REQUIRE(anchors->get("neck")->is_array());
        CHECK(anchors->get("neck")->as_array().size() == 2);
        CHECK(anchors->get("neck")->as_array()[0].as_string() == "50%");

        const auto* empty = res.value().get("empty");
        REQUIRE(empty != nullptr);
        REQUIRE(empty->is_object());
        CHECK(empty->as_object().empty());

        const auto* nested = res.value().get("nested");
        REQUIRE(nested != nullptr);
        REQUIRE(nested->get("outer") != nullptr);
        CHECK(nested->get("outer")->get("inner")->as_bool() == true);
        CHECK(nested->get("outer")->get("quoted.key")->as_int() == 42);
    }

    SUBCASE("malformed inline objects report E104") {
        auto r1 = parse_string("a: { x: 1, y: 2\n", "bad1.toon");
        CHECK_FALSE(r1.ok());
        CHECK(r1.diagnostics().items()[0].code == "E104");

        auto r2 = parse_string("a: { x: 1 } trailing\n", "bad2.toon");
        CHECK_FALSE(r2.ok());
        CHECK(r2.diagnostics().items()[0].code == "E104");

        auto r3 = parse_string("a: { missing_colon }\n", "bad3.toon");
        CHECK_FALSE(r3.ok());
        CHECK(r3.diagnostics().items()[0].code == "E104");
    }

    SUBCASE("E106 emits comma-quoting hint when table row has extra columns") {
        const std::string src = "stops[1]{offset,color}:\n  0%,alpha($palette.gold, 0.35)\n";
        auto r = parse_string(src, "bad_table.toon");
        CHECK_FALSE(r.ok());
        REQUIRE_FALSE(r.diagnostics().items().empty());
        CHECK(r.diagnostics().items()[0].code == "E106");
        CHECK(r.diagnostics().items()[0].message.find("double quotes") != std::string::npos);
    }

    SUBCASE("DocNode preserves was_quoted metadata for string scalars") {
        auto r = parse_string("a: \"hello\"\nb: hello\nc: 42\n", "quoted.toon");
        REQUIRE(r.ok());
        CHECK(r.value().get("a")->was_quoted == true);
        CHECK(r.value().get("b")->was_quoted == false);
        CHECK(r.value().get("c")->was_quoted == false);
    }

    SUBCASE("E102 emits hints for hash comments and unindented block list items") {
        auto r_hash = parse_string("# heading comment\nkind: scene\n", "hash.toon");
        CHECK_FALSE(r_hash.ok());
        REQUIRE_FALSE(r_hash.diagnostics().items().empty());
        CHECK(r_hash.diagnostics().items()[0].code == "E102");
        CHECK(r_hash.diagnostics().items()[0].message.find("//") != std::string::npos);

        auto r_list = parse_string("effects:\n- type: blur\n", "indent.toon");
        CHECK_FALSE(r_list.ok());
        REQUIRE_FALSE(r_list.diagnostics().items().empty());
        CHECK(r_list.diagnostics().items()[0].code == "E102");
        CHECK(r_list.diagnostics().items()[0].message.find("indent") != std::string::npos);
    }
}

TEST_CASE("TOON formatter canonicalizes 2-space indent, preserves // comments, and collapses blanks") {
    const std::string src =
        "// Header comment\n"
        "kind: scene\n"
        "\n\n\n"
        "artboard:\n"
        "    width: 148mm     // A5 width\n"
        "    height: 210mm    // A5 height\n"
        "\n"
        "deps:\n"
        "   // intentionally empty\n"
        "\n"
        "nodes:\n"
        "    -   id: shape_a\n"
        "        type: path\n"
        "        commands[2]{op,x,y}:\n"
        "           M,0,0\n"
        "           L,100,50\n"
        "    - id: shape_b\n"
        "      type: rect\n"
        "\n\n";

    const std::string expected =
        "// Header comment\n"
        "kind: scene\n"
        "\n"
        "artboard:\n"
        "  width: 148mm     // A5 width\n"
        "  height: 210mm    // A5 height\n"
        "\n"
        "deps:\n"
        "  // intentionally empty\n"
        "\n"
        "nodes:\n"
        "  - id: shape_a\n"
        "    type: path\n"
        "    commands[2]{op,x,y}:\n"
        "      M,0,0\n"
        "      L,100,50\n"
        "  - id: shape_b\n"
        "    type: rect\n";

    auto res = format_string(src, "messy.toon");
    INFO(res.diagnostics().format_all());
    REQUIRE(res.ok());
    CHECK(res.value().changed == true);
    CHECK(res.value().fixed_count_headers == 0);
    CHECK(res.value().formatted == expected);

    // Idempotent on second pass.
    auto res2 = format_string(res.value().formatted, "messy.toon");
    REQUIRE(res2.ok());
    CHECK(res2.value().changed == false);
    CHECK(res2.value().fixed_count_headers == 0);
    CHECK(res2.value().formatted == expected);
}

TEST_CASE("TOON formatter --fix-counts recalculates table, list, empty, and inline array headers") {
    const std::string src =
        "colors[99]{id,value}:\n"
        "  // primary color\n"
        "    bg,#101426\n"
        "    fg,#ffffff\n"
        "\n"
        "tags[1]: alpha,beta,gamma\n"
        "\n"
        "items[4]:\n"
        "    one\n"
        "    two\n"
        "\n"
        "empty[5]{id,x}:\n"
        "\n"
        "nodes:\n"
        "  - id: grad\n"
        "    type: rect\n"
        "    stops[]{offset,color}:\n"
        "      0%,#ff0000\n"
        "      50%,#00ff00\n"
        "      100%,#0000ff\n"
        "  - id: mesh\n"
        "    type: polymesh\n"
        "    vertices[1]{id,x,y}:\n"
        "      a,0px,0px\n"
        "      b,10px,0px\n"
        "      c,5px,10px\n"
        "    faces[9]{vertices,fill}:\n"
        "      \"a b c\",#ff4488\n"
        "timeline:\n"
        "  duration: 1s\n"
        "  tracks:\n"
        "    - target: grad.opacity\n"
        "      keyframes[7]{time,value,ease}:\n"
        "        0s,0,linear\n"
        "        1s,1,linear\n";

    // Without --fix-counts, strict post-validation rejects E105.
    FormatOptions no_fix;
    auto err_res = format_string(src, "counts.toon", no_fix);
    CHECK_FALSE(err_res.ok());
    CHECK(err_res.diagnostics().format_all().find("E105") != std::string::npos);

    // With --fix-counts, all headers are recalculated and result parses cleanly.
    FormatOptions fix;
    fix.fix_counts = true;
    auto ok_res = format_string(src, "counts.toon", fix);
    INFO(ok_res.diagnostics().format_all());
    REQUIRE(ok_res.ok());
    CHECK(ok_res.value().changed == true);
    CHECK(ok_res.value().fixed_count_headers == 8);
    const std::string& out = ok_res.value().formatted;
    CHECK(out.find("colors[2]{id,value}:") != std::string::npos);
    CHECK(out.find("  // primary color") != std::string::npos);
    CHECK(out.find("tags[3]: alpha,beta,gamma") != std::string::npos);
    CHECK(out.find("items[2]:") != std::string::npos);
    CHECK(out.find("empty[0]{id,x}:") != std::string::npos);
    CHECK(out.find("stops[3]{offset,color}:") != std::string::npos);
    CHECK(out.find("vertices[3]{id,x,y}:") != std::string::npos);
    CHECK(out.find("faces[1]{vertices,fill}:") != std::string::npos);
    CHECK(out.find("keyframes[2]{time,value,ease}:") != std::string::npos);

    auto second = format_string(out, "counts.toon", fix);
    REQUIRE(second.ok());
    CHECK(second.value().changed == false);
    CHECK(second.value().fixed_count_headers == 0);
}

TEST_CASE("TOON formatter rejects tabs, column mismatches, and unterminated strings") {
    FormatOptions fix;
    fix.fix_counts = true;

    auto r_tab = format_string("a:\n\tb: 1\n", "tabs.toon", fix);
    CHECK_FALSE(r_tab.ok());
    CHECK(r_tab.diagnostics().items()[0].code == "E101");

    auto r_col = format_string("colors[9]{id,value}:\n  bg,#000,extra\n", "col.toon", fix);
    CHECK_FALSE(r_col.ok());
    CHECK(r_col.diagnostics().format_all().find("E106") != std::string::npos);

    auto r_str = format_string("name: \"unterminated\n", "str.toon", fix);
    CHECK_FALSE(r_str.ok());
    CHECK(r_str.diagnostics().format_all().find("E108") != std::string::npos);
}
