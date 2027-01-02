#include "cli/app.h"
#include "fonts/font_resolver.h"
#include "toon/parser.h"

#include <array>
#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace codlustrator;

namespace {

std::filesystem::path examples_dir() {
    return std::filesystem::path(CODLUSTRATOR_EXAMPLES_DIR);
}

int invoke_cli(const std::vector<std::string>& args, std::string& out_str, std::string& err_str) {
    std::vector<const char*> argv;
    argv.reserve(args.size() + 1);
    argv.push_back("codlustrator");
    for (const auto& a : args) {
        argv.push_back(a.c_str());
    }
    std::ostringstream out;
    std::ostringstream err;
    const int rc = cli::run(static_cast<int>(argv.size()), argv.data(), out, err);
    out_str = out.str();
    err_str = err.str();
    return rc;
}

bool has_png_signature(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f.is_open()) return false;
    std::array<unsigned char, 8> sig{};
    f.read(reinterpret_cast<char*>(sig.data()), 8);
    return sig[0] == 0x89 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G' && sig[4] == 0x0D &&
           sig[5] == 0x0A && sig[6] == 0x1A && sig[7] == 0x0A;
}

struct TempDir {
    std::filesystem::path path;

    explicit TempDir(const std::string& name) {
        path = std::filesystem::temp_directory_path() / ("codlustrator_cli_" + name);
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

} // namespace

TEST_CASE("CLI --version, per-subcommand --help, guide, and usage errors") {
    std::string out, err;
    CHECK(invoke_cli({"--version"}, out, err) == 0);
    CHECK(out.find("codlustrator ") != std::string::npos);

    CHECK(invoke_cli({"--help"}, out, err) == 0);
    CHECK(out.find("guide") != std::string::npos);

    CHECK(invoke_cli({"render", "--help"}, out, err) == 0);
    CHECK(out.find("--all") != std::string::npos);
    CHECK(out.find("paths.renders") != std::string::npos);

    CHECK(invoke_cli({"init", "--help"}, out, err) == 0);
    CHECK(out.find("--no-agent") != std::string::npos);

    CHECK(invoke_cli({"guide"}, out, err) == 0);
    CHECK(out.find("# codlustrator") != std::string::npos);
    CHECK(out.find("TOON Syntax Rules") != std::string::npos);
    // Frontmatter must be stripped from CLI `guide` output
    CHECK(out.find("---\nname:") == std::string::npos);

    CHECK(invoke_cli({"unknown-cmd"}, out, err) == 2);
    CHECK(err.find("unknown command") != std::string::npos);

    // --all cannot be combined with -o or an explicit entry
    CHECK(invoke_cli({"render", "--all", "-o", "x.png"}, out, err) == 2);
    CHECK(err.find("--all") != std::string::npos);
    CHECK(invoke_cli({"render", "--all", "default"}, out, err) == 2);
}

TEST_CASE("CLI init scaffolds starter project with renders/, .gitignore, AGENTS.md, and SKILL.md") {
    TempDir tmp("init_starter");
    const std::filesystem::path proj = tmp.path / "my-art";
    std::string out, err;

    REQUIRE(invoke_cli({"init", proj.string()}, out, err) == 0);
    CHECK(std::filesystem::exists(proj / "project.toon"));
    CHECK(std::filesystem::exists(proj / ".gitignore"));
    CHECK(std::filesystem::exists(proj / "palettes" / "default.toon"));
    CHECK(std::filesystem::exists(proj / "art" / "main.toon"));
    CHECK(std::filesystem::exists(proj / "AGENTS.md"));
    CHECK(std::filesystem::exists(proj / ".agents" / "skills" / "codlustrator" / "SKILL.md"));

    // Refuses overwrite without --force
    CHECK(invoke_cli({"init", proj.string()}, out, err) == 2);
    CHECK(err.find("already exists") != std::string::npos);

    // --no-agent skips AGENTS.md and SKILL.md
    const std::filesystem::path plain_proj = tmp.path / "plain-art";
    REQUIRE(invoke_cli({"init", plain_proj.string(), "--no-agent"}, out, err) == 0);
    CHECK(std::filesystem::exists(plain_proj / "project.toon"));
    CHECK(std::filesystem::exists(plain_proj / ".gitignore"));
    CHECK_FALSE(std::filesystem::exists(plain_proj / "AGENTS.md"));
    CHECK_FALSE(std::filesystem::exists(plain_proj / ".agents"));

    // Starter project validates under --strict and renders without -o into renders/main.png!
    CHECK(invoke_cli({"check", "--project", proj.string(), "--strict"}, out, err) == 0);
    CHECK(out.find("ok: my-art") != std::string::npos);

    REQUIRE(invoke_cli({"render", "--project", proj.string()}, out, err) == 0);
    const std::filesystem::path default_png = proj / "renders" / "main.png";
    CHECK(std::filesystem::exists(default_png));
    CHECK(has_png_signature(default_png));
}

TEST_CASE("CLI render supports short entry names, custom paths.renders, and --all") {
    TempDir tmp("multi_entry");
    {
        std::ofstream f(tmp.path / "project.toon");
        f << "name: multi\n"
          << "paths:\n"
          << "  art: art\n"
          << "  renders: custom_renders\n"
          << "entries:\n"
          << "  default: @art/a\n"
          << "  poster: @art/b\n";
    }
    std::filesystem::create_directories(tmp.path / "art");
    {
        std::ofstream f(tmp.path / "art" / "a.toon");
        f << "kind: scene\nartboard:\n  width: 64px\n  height: 64px\n  background: \"#ff0000\"\n";
    }
    {
        std::ofstream f(tmp.path / "art" / "b.toon");
        f << "kind: scene\nartboard:\n  width: 80px\n  height: 40px\n  background: \"#00ff00\"\n";
    }

    std::string out, err;
    // Short entry name from `entries:`
    REQUIRE(invoke_cli({"render", "poster", "--project", tmp.path.string()}, out, err) == 0);
    CHECK(has_png_signature(tmp.path / "custom_renders" / "poster.png"));

    // --all renders every entry declared in `entries:`
    REQUIRE(invoke_cli({"render", "--all", "--project", tmp.path.string()}, out, err) == 0);
    CHECK(has_png_signature(tmp.path / "custom_renders" / "default.png"));
    CHECK(has_png_signature(tmp.path / "custom_renders" / "poster.png"));
}

TEST_CASE("CLI check, inspect, and render work end-to-end on examples/flyer") {
    const std::string flyer_dir = (examples_dir() / "flyer").string();
    std::string out, err;

    // 1. check
    REQUIRE(invoke_cli({"check", "--project", flyer_dir}, out, err) == 0);
    CHECK(out.find("ok: event-flyer-mvp") != std::string::npos);
    // Strict mode promotes system-font W310 to error (exit 1)
    CHECK(invoke_cli({"check", "--project", flyer_dir, "--strict"}, out, err) == 1);
    CHECK(err.find("E312") != std::string::npos);

    // 2. inspect --format toon --anchors (round-trip parseable by libs/toon)
    REQUIRE(invoke_cli({"inspect", "--project", flyer_dir, "--format", "toon", "--anchors"}, out,
                       err) == 0);
    auto reparsed = toon::parse_string(out, "<cli-inspect>");
    INFO(reparsed.diagnostics().format_all());
    REQUIRE(reparsed.ok());
    const auto* nodes = reparsed.value().get("nodes");
    REQUIRE(nodes != nullptr);
    bool has_hero = false, has_badge = false, has_headline = false, has_star = false;
    for (const auto& n : nodes->as_array()) {
        const std::string& id = n.get("id")->as_string();
        if (id == "hero_card") has_hero = true;
        if (id == "badge_slot.featured_badge") has_badge = true;
        if (id == "headline") has_headline = true;
        if (id.ends_with(".star_diamond")) has_star = true; // imported from @flyerlib!
    }
    CHECK(has_hero);
    CHECK(has_badge);
    CHECK(has_headline);
    CHECK(has_star);

    // 3. inspect --format json
    REQUIRE(invoke_cli({"inspect", "--project", flyer_dir, "--format", "json"}, out, err) == 0);
    CHECK(out.find("\"palette\": \"neon-night\"") != std::string::npos);

    // 4. render default (96 DPI neon-night) + alternate variant (300 DPI warm-paper + title override)
    TempDir tmp("flyer_renders");
    const std::filesystem::path neon_png = tmp.path / "neon.png";
    const std::filesystem::path warm_png = tmp.path / "warm_300dpi.png";

    REQUIRE(invoke_cli({"render", "--project", flyer_dir, "-o", neon_png.string()}, out, err) == 0);
    CHECK(has_png_signature(neon_png));
    CHECK(out.find("559x794px") != std::string::npos);

    REQUIRE(invoke_cli({"render", "--project", flyer_dir, "--palette", "@palettes/warm-paper",
                        "--param", "title=DESIGN SUMMIT", "--dpi", "300", "-o", warm_png.string()},
                       out, err) == 0);
    CHECK(has_png_signature(warm_png));
    CHECK(out.find("1748x2480px") != std::string::npos);
    CHECK(std::filesystem::file_size(warm_png) > std::filesystem::file_size(neon_png));
}

TEST_CASE("CLI check reports file:line:col errors and exits 1 on invalid project") {
    TempDir tmp("broken_proj");
    {
        std::ofstream f(tmp.path / "project.toon");
        f << "name: broken\nentries:\n  default: @art/bad\n";
    }
    std::filesystem::create_directories(tmp.path / "art");
    {
        std::ofstream f(tmp.path / "art" / "bad.toon");
        f << "kind: scene\nartboard:\n  width: 100%\n  height: 200px\n";
    }

    std::string out, err;
    CHECK(invoke_cli({"check", "--project", tmp.path.string()}, out, err) == 1);
    CHECK(err.find("E305") != std::string::npos);
}

TEST_CASE("CLI Stage 13: check --all, inspect --details --check-bounds, render --storyboard, and schema") {
    TempDir tmp("stage13_cli");
    std::filesystem::create_directories(tmp.path / "art");
    {
        std::ofstream f(tmp.path / "project.toon");
        f << "name: s13\nentries:\n  default: @art/anim\n  extra: @art/extra\n";
    }
    {
        std::ofstream f(tmp.path / "art" / "anim.toon");
        f << R"(kind: scene
artboard:
  width: 100px
  height: 100px
  background: #101020
nodes:
  - id: dot
    type: circle
    x: 10px
    y: 10px
    r: 10px
    fill: #ff4488
  - id: oob
    type: rect
    x: 90px
    y: 90px
    width: 30px
    height: 30px
    fill: #00ff00
timeline:
  duration: 1.0s
  tracks:
    - target: dot.x
      keyframes[2]{time,value,ease}:
        0.0s,10px,linear
        1.0s,60px,linear
)";
    }
    {
        std::ofstream f(tmp.path / "art" / "extra.toon");
        f << "kind: scene\nartboard:\n  width: 60px\n  height: 60px\n";
    }

    std::string out, err;

    // 1. check --all validates all entries cleanly
    REQUIRE(invoke_cli({"check", "--all", "--project", tmp.path.string()}, out, err) == 0);
    CHECK(out.find("2 scene(s)") != std::string::npos);

    // 2. inspect --details --check-bounds emits W410 and valid TOON with fill/stroke
    REQUIRE(invoke_cli({"inspect", "--details", "--check-bounds", "--project", tmp.path.string()},
                       out, err) == 0);
    CHECK(out.find("#ff4488") != std::string::npos);
    CHECK(err.find("W410") != std::string::npos);
    // Under --strict, --check-bounds promotes W410 -> E410 (exit 1)
    CHECK(invoke_cli({"inspect", "--check-bounds", "--strict", "--project", tmp.path.string()},
                     out, err) == 1);
    CHECK(err.find("E410") != std::string::npos);

    // 3. render --storyboard 2x2 writes a valid PNG
    const std::filesystem::path sb_png = tmp.path / "sb.png";
    REQUIRE(invoke_cli({"render", "--storyboard", "2x2", "-o", sb_png.string(), "--project",
                        tmp.path.string()},
                       out, err) == 0);
    CHECK(has_png_signature(sb_png));
    CHECK(out.find("4 storyboard frames, 2x2") != std::string::npos);
    // Invalid storyboard grid / conflicts -> rc=2
    CHECK(invoke_cli({"render", "--storyboard", "bad", "--project", tmp.path.string()}, out, err) ==
          2);
    CHECK(invoke_cli({"render", "--storyboard", "2x2", "--time", "0.5s", "--project",
                      tmp.path.string()},
                     out, err) == 2);
    CHECK(invoke_cli({"render", "--all", "--fps", "10", "--project", tmp.path.string()}, out,
                     err) == 2);
    CHECK(invoke_cli({"render", "--all", "--frames-dir", (tmp.path / "f").string(), "--project",
                      tmp.path.string()},
                     out, err) == 2);

    // 3b. init scaffolds assets/ directory matching project.toon
    const std::filesystem::path init_dir = tmp.path / "fresh_init";
    REQUIRE(invoke_cli({"init", init_dir.string()}, out, err) == 0);
    CHECK(std::filesystem::is_directory(init_dir / "assets"));
    CHECK(std::filesystem::is_directory(init_dir / "fonts"));
    CHECK(std::filesystem::is_directory(init_dir / "styles"));

    // 4. codlustrator schema [topic]
    REQUIRE(invoke_cli({"schema"}, out, err) == 0);
    CHECK(out.find("drop_shadow") != std::string::npos);
    REQUIRE(invoke_cli({"schema", "text"}, out, err) == 0);
    CHECK(out.find("start_offset") != std::string::npos);
    REQUIRE(invoke_cli({"schema", "cli"}, out, err) == 0);
    CHECK(out.find("--storyboard") != std::string::npos);
    CHECK(invoke_cli({"schema", "nonexistent_topic"}, out, err) == 2);

    // 5. check --all catches an unreferenced broken scene
    {
        std::ofstream f(tmp.path / "art" / "broken_unused.toon");
        f << "kind: scene\nartboard:\n  width: 100px\n  height: 100px\nnodes:\n  - id: x\n    type: rect\n    width: 10px\n    height: 10px\n    style: @styles/does_not_exist\n";
    }
    CHECK(invoke_cli({"check", "--all", "--project", tmp.path.string()}, out, err) == 1);
    CHECK(err.find("E311") != std::string::npos);
}

TEST_CASE("Stage 17 CLI: inspect --depth/--filter/--summary and render --debug-* flags") {
    TempDir tmp("cli_stage17_flags");
    std::filesystem::create_directories(tmp.path / "art");
    {
        std::ofstream f(tmp.path / "project.toon");
        f << "name: cli-s17\nentries:\n  default: @art/main\n";
    }
    {
        std::ofstream f(tmp.path / "art" / "main.toon");
        f << R"(kind: scene
artboard:
  width: 240px
  height: 160px
  background: #101420
nodes:
  - id: group_a
    type: group
    nodes:
      - id: eye_left
        type: circle
        x: 20px
        y: 20px
        r: 10px
        fill: #ffaa00
  - id: mesh_a
    type: polymesh
    vertices[3]{id,x,y}:
      v0,120px,30px
      v1,90px,100px
      v2,150px,100px
    faces[1]{vertices,fill}:
      "v0 v1 v2",#3388ff
)";
    }

    std::string out, err;

    // inspect --depth 1
    REQUIRE(invoke_cli({"inspect", "--depth", "1", "--project", tmp.path.string()}, out, err) == 0);
    CHECK(out.find("group_a") != std::string::npos);
    CHECK(out.find("eye_left") == std::string::npos);

    // inspect --filter "*eye*"
    REQUIRE(invoke_cli({"inspect", "--filter", "*eye*", "--project", tmp.path.string()}, out,
                       err) == 0);
    CHECK(out.find("group_a.eye_left") != std::string::npos);
    CHECK(out.find("mesh_a") == std::string::npos);

    // inspect --summary
    REQUIRE(invoke_cli({"inspect", "--summary", "--project", tmp.path.string()}, out, err) == 0);
    CHECK(out.find("children") != std::string::npos);
    CHECK(out.find("mesh_a.face_0") == std::string::npos);

    // Invalid --depth 0 -> exit 2
    CHECK(invoke_cli({"inspect", "--depth", "0", "--project", tmp.path.string()}, out, err) == 2);

    // render --debug-grid (default step), --debug-grid 80, --debug-grid=40px, --debug-anchors, --debug-mesh
    const std::filesystem::path p1 = tmp.path / "ov1.png";
    REQUIRE(invoke_cli({"render", "--debug-grid", "--debug-anchors", "--debug-mesh", "-o",
                        p1.string(), "--project", tmp.path.string()},
                       out, err) == 0);
    CHECK(has_png_signature(p1));

    const std::filesystem::path p2 = tmp.path / "ov2.png";
    REQUIRE(invoke_cli({"render", "--debug-grid", "80", "-o", p2.string(), "--project",
                        tmp.path.string()},
                       out, err) == 0);
    CHECK(has_png_signature(p2));

    const std::filesystem::path p3 = tmp.path / "ov3.png";
    REQUIRE(invoke_cli({"render", "--debug-grid=40px", "-o", p3.string(), "--project",
                        tmp.path.string()},
                       out, err) == 0);
    CHECK(has_png_signature(p3));

    // --debug-grid followed by entry name ('default') does not treat 'default' as a grid step
    const std::filesystem::path p4 = tmp.path / "ov4.png";
    REQUIRE(invoke_cli({"render", "--debug-grid", "default", "-o", p4.string(), "--project",
                        tmp.path.string()},
                       out, err) == 0);
    CHECK(has_png_signature(p4));

    // Invalid --debug-grid=abc -> exit 2
    CHECK(invoke_cli({"render", "--debug-grid=abc", "--project", tmp.path.string()}, out, err) ==
          2);
}

TEST_CASE("CLI: codlustrator bake writes standalone scene/component without mutating source") {
    TempDir tmp("cli_stage18_bake");
    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        const auto full = tmp.path / rel;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream f(full, std::ios::out | std::ios::binary);
        f << content;
    };
    write_f("project.toon", "name: bake-cli\nentries:\n  default: @art/main\n");
    const std::string src_toon = R"TOON(kind: scene
artboard:
  width: 240px
  height: 240px
  background: #101018
nodes:
  - id: stem
    type: path
    curve: smooth
    points[3]{id,x,y}:
      p0,120px,20px
      p1,120px,120px
      p2,120px,220px
    stroke:
      color: #44dd88
      width: 4px
    deform:
      - type: sway
        amplitude: 30px
        anchor: start
        axis: x
timeline:
  duration: 1.0s
  tracks:
    - target: stem.deform[0].amplitude
      keyframes[2]{time,value}:
        0s,0px
        1s,40px
)TOON";
    write_f("art/main.toon", src_toon);

    std::string out, err;
    // Missing -o -> exit 2
    CHECK(invoke_cli({"bake", "--project", tmp.path.string()}, out, err) == 2);

    // Whole scene bake at --time 1s
    const std::filesystem::path baked_scene = tmp.path / "art" / "baked_scene.toon";
    REQUIRE(invoke_cli({"bake", "--time", "1s", "-o", baked_scene.string(), "--project",
                        tmp.path.string()},
                       out, err) == 0);
    CHECK(out.find("baked") != std::string::npos);

    // Node subtree bake as kind: component
    const std::filesystem::path baked_comp = tmp.path / "art" / "baked_stem.toon";
    REQUIRE(invoke_cli({"bake", "--node", "stem", "--time", "0.5s", "-o", baked_comp.string(),
                        "--project", tmp.path.string()},
                       out, err) == 0);
    CHECK(out.find("component: stem") != std::string::npos);

    // Verify source file was NOT mutated
    {
        std::ifstream f(tmp.path / "art" / "main.toon", std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        CHECK(ss.str() == src_toon);
    }

    // Verify baked files contain no `deform:` and pass `codlustrator check --all`
    {
        std::ifstream f(baked_comp, std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        const std::string comp_str = ss.str();
        CHECK(comp_str.find("kind: component") != std::string::npos);
        CHECK(comp_str.find("deform:") == std::string::npos);
    }
    REQUIRE(invoke_cli({"check", "--all", "--project", tmp.path.string()}, out, err) == 0);
}

TEST_CASE("Stage 16 CLI: W412/E412 check-bounds and updated schema pattern/text topics") {
    TempDir tmp("stage16_cli");
    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::filesystem::create_directories((tmp.path / rel).parent_path());
        std::ofstream f(tmp.path / rel, std::ios::binary);
        f << content;
    };
    write_f("project.toon", "name: s16\nentries:\n  default: @art/main\n");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 300px
  height: 200px
nodes:
  - id: body_txt
    type: text
    content: "Line 1\nLine 2\nLine 3\nLine 4"
    size: 20px
    max_width: 200px
    max_height: 35px
    wrap: word
)");

    std::string out, err;
    REQUIRE(invoke_cli({"check", "--check-bounds", "--project", tmp.path.string()}, out, err) == 0);
    CHECK(err.find("W412") != std::string::npos);
    CHECK(err.find("body_txt") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--check-bounds", "--strict", "--project", tmp.path.string()}, out,
                     err) == 1);
    CHECK(err.find("E412") != std::string::npos);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"inspect", "--check-bounds", "--project", tmp.path.string()}, out, err) ==
            0);
    CHECK(err.find("W412") != std::string::npos);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"schema", "pattern"}, out, err) == 0);
    CHECK(out.find("`offsets`") != std::string::npos);
    CHECK(out.find("`spacing_ease`") != std::string::npos);
    CHECK(out.find("`align_origin`") != std::string::npos);
    CHECK(out.find("`anchor`") != std::string::npos);
    CHECK(out.find("`$kept_i`") != std::string::npos);
    CHECK(out.find("`scale_x`") != std::string::npos);
    CHECK(out.find("`ref`") != std::string::npos);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"schema", "text"}, out, err) == 0);
    CHECK(out.find("`text_baseline`") != std::string::npos);
    CHECK(out.find("`baseline_offset`") != std::string::npos);
}

TEST_CASE("Stage 19 CLI: codlustrator brushes discovery and bake --bake-strokes round-trip") {
    TempDir tmp("stage19_cli");
    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::filesystem::create_directories((tmp.path / rel).parent_path());
        std::ofstream f(tmp.path / rel, std::ios::binary);
        f << content;
    };
    write_f("dep/project.toon", "name: dep_brushes\n");
    write_f("dep/brushes/dep_ink.toon", R"(kind: brush
type: calligraphic
medium: ink
tags: [manga, textured]
nib_angle: 35deg
roundness: 0.25
)");
    write_f("project.toon", R"(name: s19_cli
deps:
  pack: ./dep
entries:
  default: @art/main
)");
    write_f("brushes/local_pen.toon", R"(kind: brush
type: width_profile
medium: pen
tags: [manga, clean]
profile[3]{t,width}:
  0,0.1
  0.5,1.0
  1,0.1
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 120px
nodes:
  - id: stroke_only
    type: line
    x1: 20px
    y1: 40px
    x2: 180px
    y2: 40px
    stroke: { color: #112233, width: 8px, brush: @std/brushes/gpen }
  - id: filled_box
    type: rect
    x: 40px
    y: 60px
    width: 100px
    height: 40px
    fill: #ffcc00
    stroke: { color: #111111, width: 4px, brush: @brushes/local_pen }
)");

    std::string out, err;
    REQUIRE(invoke_cli({"brushes", "--tag", "manga", "--project", tmp.path.string()}, out, err) ==
            0);
    CHECK(out.find("@std/brushes/gpen") != std::string::npos);
    CHECK(out.find("@brushes/local_pen") != std::string::npos);
    CHECK(out.find("@pack/brushes/dep_ink") != std::string::npos);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"brushes", "--medium", "ink", "--tag", "line-boil", "--format", "json"},
                       out, err) == 0);
    CHECK(out.find("\"@std/brushes/cartoon_boil\"") != std::string::npos);
    CHECK(out.find("\"@std/brushes/gpen\"") == std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"brushes", "--medium", "invalid"}, out, err) == 2);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"schema", "brush"}, out, err) == 0);
    CHECK(out.find("width_profile") != std::string::npos);
    CHECK(out.find("recommended_width") != std::string::npos);

    // Bake --bake-strokes produces standalone .toon without brush refs that checks & renders cleanly.
    const auto baked_dir = tmp.path / "baked_proj";
    std::filesystem::create_directories(baked_dir / "art");
    {
        std::ofstream pf(baked_dir / "project.toon", std::ios::binary);
        pf << "name: baked_s19\nentries:\n  default: @art/baked\n";
    }
    const auto baked_toon = baked_dir / "art" / "baked.toon";
    out.clear();
    err.clear();
    REQUIRE(invoke_cli(
                {"bake", "--bake-strokes", "-p", tmp.path.string(), "-o", baked_toon.string()}, out,
                err) == 0);
    {
        std::ifstream bf(baked_toon, std::ios::binary);
        std::ostringstream ss;
        ss << bf.rdbuf();
        const std::string content = ss.str();
        CHECK(content.find("brush:") == std::string::npos);
        CHECK(content.find("stroke_only") != std::string::npos);
        CHECK(content.find("filled_box_fill") != std::string::npos);
        CHECK(content.find("filled_box_stroke") != std::string::npos);
    }
    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "-p", baked_dir.string()}, out, err) == 0);
}

TEST_CASE("CLI: unknown --param fails with E406 and suggestion") {
    TempDir tmp("param_typo");
    std::filesystem::create_directories(tmp.path / "art");
    {
        std::ofstream pf(tmp.path / "project.toon", std::ios::binary);
        pf << "name: cli_param_typo\nentries:\n  default: @art/main\n";
    }
    {
        std::ofstream sf(tmp.path / "art" / "main.toon", std::ios::binary);
        sf << R"(kind: scene
params:
  bloom_scale: { type: Number, default: 1.0 }
artboard: { width: 100px, height: 100px }
nodes:
  - type: rect
    width: "20px * $bloom_scale"
    height: 20px
    fill: #ff0000
)";
    }
    std::string out, err;
    const int rc =
        invoke_cli({"check", "-p", tmp.path.string(), "--param", "bloom_scal=1.5"}, out, err);
    CHECK(rc != 0);
    CHECK(err.find("E406") != std::string::npos);
    CHECK(err.find("bloom_scale") != std::string::npos);
}

TEST_CASE("Stage 22 CLI: check and check --check-bounds emit W311/E311 once without duplicates") {
    TempDir tmp("s22_w311_cli");
    std::filesystem::create_directories(tmp.path / "art");
    std::filesystem::create_directories(tmp.path / "fonts");
    {
        std::ofstream pf(tmp.path / "project.toon", std::ios::binary);
        pf << "name: cli_w311\nentries:\n  default: @art/main\n";
    }
    {
        fonts::FontResolver resolver;
        auto dj = resolver.resolve_system_font("DejaVu Sans", 400, false, {"t", 1, 1, 1}, false);
        REQUIRE(dj.ok());
        std::filesystem::copy_file(dj.value().file_path, tmp.path / "fonts" / "DejaVuSans.ttf",
                                   std::filesystem::copy_options::overwrite_existing);
        std::ofstream ff(tmp.path / "fonts" / "sans.toon", std::ios::binary);
        ff << "kind: font\nsource: file\npath: fonts/DejaVuSans.ttf\n";
    }
    {
        std::ofstream sf(tmp.path / "art" / "main.toon", std::ios::binary);
        sf << R"(kind: scene
artboard: { width: 200px, height: 100px }
nodes:
  - id: glyph_node
    type: text
    content: "Hi 🚀"
    font: @fonts/sans
    size: 20px
)";
    }

    auto count_occurrences = [](const std::string& hay, const std::string& needle) {
        size_t count = 0;
        size_t pos = 0;
        while ((pos = hay.find(needle, pos)) != std::string::npos) {
            ++count;
            pos += needle.size();
        }
        return count;
    };

    std::string out, err;
    CHECK(invoke_cli({"check", "-p", tmp.path.string()}, out, err) == 0);
    CHECK(count_occurrences(err, "W311") == 1);
    CHECK(err.find("U+1F680") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--check-bounds", "-p", tmp.path.string()}, out, err) == 0);
    CHECK(count_occurrences(err, "W311") == 1);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--strict", "-p", tmp.path.string()}, out, err) == 1);
    CHECK(err.find("E311") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--all", "--strict", "-p", tmp.path.string()}, out, err) == 1);
    CHECK(err.find("E311") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"inspect", "--check-bounds", "--details", "-p", tmp.path.string()}, out,
                     err) == 0);
    CHECK(out.find("line_advance_px") != std::string::npos);
    CHECK(count_occurrences(err, "W311") == 1);
}

TEST_CASE("Stage 23 CLI: info command outputs valid TOON and JSON summaries") {
    std::string out, err;
    const std::filesystem::path flyer = examples_dir() / "flyer";

    REQUIRE(invoke_cli({"info", "-p", flyer.string()}, out, err) == 0);
    auto reparsed = toon::parse_string(out, "<cli-info>");
    INFO(reparsed.diagnostics().format_all());
    REQUIRE(reparsed.ok());
    CHECK(reparsed.value().get("project")->get("name")->as_string() == "event-flyer-mvp");
    CHECK(reparsed.value().get("entries")->as_array().size() == 1);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"info", "default", "-p", flyer.string(), "--format", "json"}, out, err) ==
            0);
    CHECK(out.find("\"name\": \"event-flyer-mvp\"") != std::string::npos);
    CHECK(out.find("\"params\": [") != std::string::npos);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"info", "-p", flyer.string(), "--palette", "@palettes/warm-paper"}, out,
                       err) == 0);
    CHECK(out.find("active_palette: warm-paper") != std::string::npos);

    CHECK(invoke_cli({"info", "missing_entry", "-p", flyer.string()}, out, err) == 1);
    CHECK(err.find("E400") != std::string::npos);

    CHECK(invoke_cli({"info", "--bad-flag"}, out, err) == 2);
    CHECK(err.find("unknown option") != std::string::npos);
}

TEST_CASE("Stage 23 CLI: fmt formats atomically, supports --check and --fix-counts") {
    TempDir tmp("stage23_fmt");
    std::filesystem::create_directories(tmp.path / "palettes");
    std::filesystem::create_directories(tmp.path / "art");

    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        std::ofstream f(tmp.path / rel, std::ios::out | std::ios::binary);
        f << content;
    };
    auto read_f = [&](const std::filesystem::path& rel) {
        std::ifstream f(tmp.path / rel, std::ios::in | std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        return ss.str();
    };

    write_f("project.toon", "name: fmt-demo\nentries:\n  default: @art/main\n");
    const std::string messy_palette =
        "// Palette comment\n"
        "kind: palette\n"
        "colors[9]{id,value}:\n"
        "    bg,#101426\n"
        "    fg,#ffffff\n";
    write_f("palettes/default.toon", messy_palette);
    write_f("art/main.toon",
            "kind: scene\nartboard:\n    width: 100px\n    height: 100px\n");

    std::string out, err;
    // --check without --fix-counts fails with E105 and leaves file untouched.
    CHECK(invoke_cli({"fmt", "--check", "-p", tmp.path.string()}, out, err) == 1);
    CHECK(err.find("E105") != std::string::npos);
    CHECK(read_f("palettes/default.toon") == messy_palette);

    // --check --fix-counts reports would reformat (exit 1) and does not write.
    out.clear();
    err.clear();
    CHECK(invoke_cli({"fmt", "--check", "--fix-counts", "-p", tmp.path.string()}, out, err) == 1);
    CHECK(out.find("would reformat") != std::string::npos);
    CHECK(read_f("palettes/default.toon") == messy_palette);

    // Explicit file argument with --fix-counts rewrites palette atomically, leaves art/main alone.
    out.clear();
    err.clear();
    CHECK(invoke_cli({"fmt", "--fix-counts", (tmp.path / "palettes" / "default.toon").string()},
                     out, err) == 0);
    CHECK(out.find("fixed 1 count(s)") != std::string::npos);
    const std::string fixed_palette = read_f("palettes/default.toon");
    CHECK(fixed_palette.find("// Palette comment") != std::string::npos);
    CHECK(fixed_palette.find("colors[2]{id,value}:") != std::string::npos);
    CHECK(fixed_palette.find("\n  bg,#101426\n") != std::string::npos);
    CHECK(read_f("art/main.toon").find("    width: 100px") != std::string::npos);

    // Formatting whole project fixes art/main.toon; subsequent --check exits 0.
    out.clear();
    err.clear();
    CHECK(invoke_cli({"fmt", "-p", tmp.path.string()}, out, err) == 0);
    CHECK(invoke_cli({"fmt", "--check", "-p", tmp.path.string()}, out, err) == 0);
    CHECK(invoke_cli({"check", "-p", tmp.path.string()}, out, err) == 0);
}

TEST_CASE("Stage 23 CLI: check --check-bounds --strict flags mid-timeline exit") {
    TempDir tmp("stage23_exit_cli");
    std::filesystem::create_directories(tmp.path / "art");
    {
        std::ofstream pf(tmp.path / "project.toon", std::ios::binary);
        pf << "name: exit-cli\nentries:\n  default: @art/main\n";
    }
    {
        std::ofstream sf(tmp.path / "art" / "main.toon", std::ios::binary);
        sf << R"(kind: scene
artboard:
  width: 200px
  height: 100px
nodes:
  - id: runner
    type: rect
    x: 40px
    y: 20px
    width: 40px
    height: 40px
    fill: #44aaee
timeline:
  duration: 1s
  tracks:
    - target: runner.x
      keyframes[3]{time,value,ease}:
        0s,40px,linear
        0.5s,220px,linear
        1s,40px,linear
)";
    }

    std::string out, err;
    CHECK(invoke_cli({"check", "--check-bounds", "-p", tmp.path.string()}, out, err) == 0);
    CHECK(err.find("W410") != std::string::npos);
    CHECK(err.find("exits artboard") != std::string::npos);
    CHECK(err.find("t=0.5s") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--check-bounds", "--strict", "-p", tmp.path.string()}, out, err) ==
          1);
    CHECK(err.find("E410") != std::string::npos);
}

TEST_CASE("CLI: modular bake default deduplication, deformed composite split, --keep-refs, and --flat") {
    TempDir tmp("cli_modular_bake");
    auto write_f = [&](const std::filesystem::path& rel, const std::string& content) {
        const auto p = tmp.path / rel;
        std::filesystem::create_directories(p.parent_path());
        std::ofstream f(p, std::ios::binary);
        f << content;
    };
    auto read_f = [&](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        return ss.str();
    };

    write_f("project.toon", "name: mod-bake\nentries:\n  default: @art/main\n");
    write_f("art/parts/petal.toon", R"(kind: component
bounds: auto
nodes:
  - id: blade
    type: rect
    width: 24px
    height: 12px
    rx: 4px
    fill: #ff5588
)");
    write_f("art/parts/center.toon", R"(kind: component
bounds: auto
nodes:
  - id: core
    type: circle
    x: 6px
    y: 0px
    r: 6px
    fill: #ffcc00
)");
    write_f("art/parts/flower.toon", R"(kind: component
bounds: auto
nodes:
  - id: petal
    type: use
    ref: ./petal
  - id: center
    type: use
    ref: ./center
)");
    write_f("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 300px
  background: #101426
nodes:
  - id: clean_flower
    type: use
    ref: @art/parts/flower
    x: 20px
    y: 20px
  - id: row_clean
    type: pattern
    mode: linear
    x: 20px
    y: 70px
    count: 4
    step: [50px, 0px]
    node:
      type: use
      ref: @art/parts/flower
  - id: row_bent
    type: pattern
    mode: linear
    x: 20px
    y: 140px
    count: 3
    step: [50px, 0px]
    deform:
      - type: bend
        angle: 40deg
    node:
      type: use
      ref: @art/parts/flower
  - id: inline_dots
    type: pattern
    mode: linear
    x: 20px
    y: 220px
    count: 4
    step: [25px, 0px]
    node:
      type: circle
      r: 6px
      fill: #38e8ff
  - id: title_lbl
    type: text
    x: 20px
    y: 260px
    content: "Modular"
    size: 18px
    text_align: center
    letter_spacing: 1.2
    fill: #ffffff
    anchors:
      badge: [50%, 0px]
)");

    std::string out, err;

    // --flat and --keep-refs conflict returns exit 2
    CHECK(invoke_cli({"bake", "--flat", "--keep-refs", "-p", tmp.path.string(), "-o",
                      (tmp.path / "art" / "bad.toon").string()},
                     out, err) == 2);

    // 1. Default modular bake: self-contained, deduplicated, preserves composite subcomponents
    const auto mod_out = tmp.path / "art" / "baked_mod.toon";
    const auto mod_dir = tmp.path / "art" / "baked_mod";
    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"bake", "-p", tmp.path.string(), "-o", mod_out.string()}, out, err) == 0);
    CHECK(out.find("baked") != std::string::npos);
    CHECK(out.find("component(s) in") != std::string::npos);
    CHECK(out.find("kind: scene") == std::string::npos); // never dumps TOON to stdout

    REQUIRE(std::filesystem::exists(mod_out));
    REQUIRE(std::filesystem::is_directory(mod_dir));
    const std::string mod_main = read_f(mod_out);
    CHECK(mod_main.find("deform:") == std::string::npos);
    CHECK(mod_main.find("ref: ./baked_mod/flower") != std::string::npos);
    CHECK(mod_main.find("ref: ./baked_mod/inline_dots_item") != std::string::npos);
    CHECK(mod_main.find("text_align: center") != std::string::npos);
    CHECK(mod_main.find("letter_spacing: 1.2") != std::string::npos);
    CHECK(mod_main.find("anchors:") != std::string::npos);
    // Clean flower + 4 clean pattern copies deduplicate into one flower/petal/center set,
    // while bent instances preserve internal petal/center split as separate files.
    CHECK(std::filesystem::exists(mod_dir / "flower.toon"));
    CHECK(std::filesystem::exists(mod_dir / "petal.toon"));
    CHECK(std::filesystem::exists(mod_dir / "center.toon"));
    CHECK(std::filesystem::exists(mod_dir / "inline_dots_item.toon"));
    CHECK_FALSE(std::filesystem::exists(mod_dir / "inline_dots_item_2.toon"));
    const std::string flower_baked = read_f(mod_dir / "flower.toon");
    CHECK(flower_baked.find("ref: ./petal") != std::string::npos);
    CHECK(flower_baked.find("ref: ./center") != std::string::npos);
    // Deformed copies generated distinct component files (e.g. flower_2.toon)
    CHECK(std::filesystem::exists(mod_dir / "flower_2.toon"));

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--all", "-p", tmp.path.string()}, out, err) == 0);

    // 2. --keep-refs: keeps @art/parts/flower for clean_flower & row_clean, materializes row_bent
    const auto refs_out = tmp.path / "art" / "baked_refs.toon";
    const auto refs_dir = tmp.path / "art" / "baked_refs";
    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"bake", "--keep-refs", "-p", tmp.path.string(), "-o", refs_out.string()},
                       out, err) == 0);
    const std::string refs_main = read_f(refs_out);
    CHECK(refs_main.find("ref: @art/parts/flower") != std::string::npos);
    CHECK(refs_main.find("ref: ./baked_refs/flower") != std::string::npos);
    CHECK(std::filesystem::is_directory(refs_dir));

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--all", "-p", tmp.path.string()}, out, err) == 0);

    // 3. --flat: single monolithic file, no parts dir, zero E216 duplicate ID collisions
    const auto flat_out = tmp.path / "art" / "baked_flat.toon";
    const auto flat_dir = tmp.path / "art" / "baked_flat";
    out.clear();
    err.clear();
    REQUIRE(invoke_cli({"bake", "--flat", "-p", tmp.path.string(), "-o", flat_out.string()}, out,
                       err) == 0);
    CHECK(out.find("component(s) in") == std::string::npos);
    CHECK_FALSE(std::filesystem::exists(flat_dir));
    const std::string flat_main = read_f(flat_out);
    CHECK(flat_main.find("type: use") == std::string::npos);
    CHECK(flat_main.find("deform:") == std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"check", "--all", "-p", tmp.path.string()}, out, err) == 0);
}

TEST_CASE("CLI v0.3.1: brushes --tag supports custom_tags and render suggests @art ref for .toon path") {
    TempDir tmp("v031_cli");
    std::filesystem::create_directories(tmp.path / "art");
    std::filesystem::create_directories(tmp.path / "brushes");
    {
        std::ofstream pf(tmp.path / "project.toon", std::ios::binary);
        pf << "name: v031_cli\nentries:\n  default: @art/main\n";
    }
    {
        std::ofstream bf(tmp.path / "brushes" / "custom.toon", std::ios::binary);
        bf << R"(kind: brush_collection
custom_tags: [eyelash]
brushes:
  upper_lash:
    type: width_profile
    medium: ink
    tags: [anime, eyelash]
    recommended_width: [4px, 16px]
    profile[2]{t,width}:
      0.0,0.2
      1.0,1.0
)";
    }
    {
        std::ofstream sf(tmp.path / "art" / "main.toon", std::ios::binary);
        sf << R"(kind: scene
artboard: { width: 100px, height: 100px }
nodes: []
)";
    }

    std::string out, err;
    REQUIRE(invoke_cli({"brushes", "-p", tmp.path.string(), "--tag", "eyelash"}, out, err) == 0);
    CHECK(out.find("eyelash") != std::string::npos);
    CHECK(out.find("@brushes/custom.upper_lash") != std::string::npos);

    out.clear();
    err.clear();
    REQUIRE(invoke_cli(
                {"brushes", "-p", tmp.path.string(), "--tag", "eyelash", "--format", "json"}, out,
                err) == 0);
    CHECK(out.find("\"eyelash\"") != std::string::npos);
    CHECK(out.find("@brushes/custom.upper_lash") != std::string::npos);

    out.clear();
    err.clear();
    CHECK(invoke_cli({"render", "art/main.toon", "-p", tmp.path.string()}, out, err) == 1);
    CHECK(err.find("E400") != std::string::npos);
    CHECK(err.find("@art/main") != std::string::npos);
    CHECK(err.find("project.toon:2:1") == std::string::npos);
}
