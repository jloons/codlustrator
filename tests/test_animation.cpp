#include "cli/app.h"
#include "eval/animation.h"
#include "eval/evaluator.h"
#include "schema/registry.h"
#include "loader/project_loader.h"
#include "toon/parser.h"

#include <array>
#include <cmath>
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

bool has_gif_signature(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f.is_open()) return false;
    std::array<char, 6> sig{};
    f.read(sig.data(), 6);
    return std::string(sig.data(), 6) == "GIF89a";
}

struct TempProject {
    std::filesystem::path path;

    explicit TempProject(const std::string& name) {
        path = std::filesystem::temp_directory_path() / ("codlustrator_anim_" + name);
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path);
    }

    ~TempProject() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    void write_file(const std::string& rel, const std::string& content) const {
        const auto full = path / rel;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream f(full);
        f << content;
    }
};

} // namespace

TEST_CASE("Easing curves and timeline time sampling behave deterministically") {
    using eval::evaluate_easing;
    using eval::sample_timeline_time;
    using ir::EaseKind;
    using ir::EasingIR;

    // Linear
    EasingIR linear{EaseKind::Linear, 0.0, 0.0, 1.0, 1.0};
    CHECK(evaluate_easing(linear, 0.0) == doctest::Approx(0.0));
    CHECK(evaluate_easing(linear, 0.25) == doctest::Approx(0.25));
    CHECK(evaluate_easing(linear, 1.0) == doctest::Approx(1.0));

    // Step
    EasingIR step{EaseKind::Step, 0.0, 0.0, 1.0, 1.0};
    CHECK(evaluate_easing(step, 0.0) == doctest::Approx(0.0));
    CHECK(evaluate_easing(step, 0.99) == doctest::Approx(0.0));
    CHECK(evaluate_easing(step, 1.0) == doctest::Approx(1.0));

    // EaseIn is slower at the start than linear; EaseOut is faster at the start
    EasingIR ease_in{EaseKind::EaseIn, 0.42, 0.0, 1.0, 1.0};
    EasingIR ease_out{EaseKind::EaseOut, 0.0, 0.0, 0.58, 1.0};
    EasingIR ease_in_out{EaseKind::EaseInOut, 0.42, 0.0, 0.58, 1.0};
    EasingIR custom_cubic{EaseKind::CubicBezier, 0.42, 0.0, 0.58, 1.0};

    CHECK(evaluate_easing(ease_in, 0.25) < 0.25);
    CHECK(evaluate_easing(ease_out, 0.25) > 0.25);
    CHECK(evaluate_easing(ease_in_out, 0.5) == doctest::Approx(0.5).epsilon(1e-4));
    CHECK(evaluate_easing(custom_cubic, 0.5) == doctest::Approx(0.5).epsilon(1e-4));
    CHECK(evaluate_easing(custom_cubic, 0.25) ==
          doctest::Approx(evaluate_easing(ease_in_out, 0.25)).epsilon(1e-6));

    // Clamping vs looping
    CHECK(sample_timeline_time(-0.5, 2.0, false) == doctest::Approx(0.0));
    CHECK(sample_timeline_time(3.5, 2.0, false) == doctest::Approx(2.0));
    CHECK(sample_timeline_time(2.5, 2.0, true) == doctest::Approx(0.5));
    CHECK(sample_timeline_time(-0.5, 2.0, true) == doctest::Approx(1.5));
}

TEST_CASE("Loader validates timeline schema and reports E217 on invalid inputs") {
    SUBCASE("negative duration -> E217") {
        TempProject tmp("neg_dur");
        tmp.write_file("project.toon", "name: t\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
timeline:
  duration: -1.0s
  tracks: []
)");
        auto res = loader::load_project(tmp.path);
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().format_all().find("E217") != std::string::npos);
    }

    SUBCASE("non-monotonic keyframe times -> E217") {
        TempProject tmp("non_mono");
        tmp.write_file("project.toon", "name: t\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: box
    type: rect
    width: 20px
    height: 20px
timeline:
  duration: 2.0s
  tracks:
    - target: box.x
      keyframes[2]{time,value,ease}:
        1.0s,10px,linear
        0.5s,20px,linear
)");
        auto res = loader::load_project(tmp.path);
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().format_all().find("E217") != std::string::npos);
    }

    SUBCASE("invalid easing spec -> E217") {
        TempProject tmp("bad_ease");
        tmp.write_file("project.toon", "name: t\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: box
    type: rect
    width: 20px
    height: 20px
timeline:
  duration: 1.0s
  tracks:
    - target: box.x
      keyframes[2]{time,value,ease}:
        0.0s,10px,bounce-magic
        1.0s,50px,linear
)");
        auto res = loader::load_project(tmp.path);
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().format_all().find("E217") != std::string::npos);
    }

    SUBCASE("unsupported animated property -> E217") {
        TempProject tmp("bad_prop");
        tmp.write_file("project.toon", "name: t\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: box
    type: rect
    width: 20px
    height: 20px
timeline:
  duration: 1.0s
  tracks:
    - target: box.text
      keyframes[2]{time,value,ease}:
        0.0s,"a",linear
        1.0s,"b",linear
)");
        auto res = loader::load_project(tmp.path);
        CHECK_FALSE(res.ok());
        CHECK(res.diagnostics().format_all().find("E217") != std::string::npos);
    }
}

TEST_CASE("Articulated rig kinematics and color interpolation on examples/rig") {
    const std::filesystem::path rig_dir = examples_dir() / "rig";
    auto loaded = loader::load_project(rig_dir);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    auto eval_at = [&](double t) {
        eval::EvalOptions opts;
        opts.time_sec = t;
        auto res = eval::evaluate_project(loaded.value(), opts);
        INFO(res.diagnostics().format_all());
        REQUIRE(res.ok());
        return std::move(res).value();
    };

    const auto s0 = eval_at(0.0);
    const auto s_mid = eval_at(0.5);
    const auto s1 = eval_at(1.0);

    CHECK(s0.duration_sec == doctest::Approx(2.0));
    CHECK(s0.loop == true);

    const auto* hand0 = s0.find_by_id("hand");
    const auto* hand_mid = s_mid.find_by_id("hand");
    const auto* hand1 = s1.find_by_id("hand");
    const auto* forearm0 = s0.find_by_id("forearm");
    const auto* forearm1 = s1.find_by_id("forearm");
    REQUIRE(hand0 != nullptr);
    REQUIRE(hand_mid != nullptr);
    REQUIRE(hand1 != nullptr);
    REQUIRE(forearm0 != nullptr);
    REQUIRE(forearm1 != nullptr);

    // As upper_arm and forearm rotate further counter-clockwise from t=0 -> t=0.5 -> t=1.0,
    // the attached forearm and hand must move upward (decreasing y).
    CHECK(forearm1->world_bounds.y < forearm0->world_bounds.y);
    CHECK(hand_mid->world_bounds.y < hand0->world_bounds.y);
    CHECK(hand1->world_bounds.y < hand_mid->world_bounds.y);

    // Color track on hand.fill pulses brighter at t=1.0 than t=0.0
    const auto* c0 = std::get_if<eval::EvaluatedCircle>(&hand0->payload);
    const auto* c1 = std::get_if<eval::EvaluatedCircle>(&hand1->payload);
    REQUIRE(c0 != nullptr);
    REQUIRE(c1 != nullptr);
    REQUIRE(c0->fill.has_value());
    REQUIRE(c1->fill.has_value());
    REQUIRE(c0->fill->is_solid());
    REQUIRE(c1->fill->is_solid());
    CHECK(c1->fill->as_solid()->r > c0->fill->as_solid()->r);
}

TEST_CASE("CLI animation flags: inspect --time, render --time, GIF, frames-dir, and conflict checks") {
    const std::string rig_dir = (examples_dir() / "rig").string();
    std::string out, err;

    // 1. inspect --time 0.5s --anchors
    REQUIRE(invoke_cli({"inspect", "--project", rig_dir, "--time", "0.5s", "--anchors"}, out,
                       err) == 0);
    auto reparsed = toon::parse_string(out, "<rig-inspect>");
    INFO(reparsed.diagnostics().format_all());
    REQUIRE(reparsed.ok());
    CHECK(out.find("hand") != std::string::npos);

    TempProject tmp("cli_exports");

    // 2. render --time 0.5s -o frame.png
    const std::filesystem::path single_png = tmp.path / "frame.png";
    REQUIRE(invoke_cli({"render", "--project", rig_dir, "--time", "0.5s", "-o",
                        single_png.string()},
                       out, err) == 0);
    CHECK(has_png_signature(single_png));

    // 3. render --fps 10 -o anim.gif
    const std::filesystem::path anim_gif = tmp.path / "anim.gif";
    REQUIRE(invoke_cli({"render", "--project", rig_dir, "--fps", "10", "-o", anim_gif.string()},
                       out, err) == 0);
    CHECK(has_gif_signature(anim_gif));
    CHECK(std::filesystem::file_size(anim_gif) > 500);

    // 4. render --fps 5 --frames-dir <dir> (2.0s * 5fps = 10 frames)
    const std::filesystem::path frames_dir = tmp.path / "frames";
    REQUIRE(invoke_cli({"render", "--project", rig_dir, "--fps", "5", "--frames-dir",
                        frames_dir.string()},
                       out, err) == 0);
    CHECK(has_png_signature(frames_dir / "frame_0001.png"));
    CHECK(has_png_signature(frames_dir / "frame_0010.png"));
    CHECK_FALSE(std::filesystem::exists(frames_dir / "frame_0011.png"));

    // 5. Conflict: --time + --fps -> exit 2
    CHECK(invoke_cli({"render", "--project", rig_dir, "--time", "0.5s", "--fps", "10", "-o",
                      anim_gif.string()},
                     out, err) == 2);
    CHECK(err.find("--time") != std::string::npos);
}

TEST_CASE("Timeline validates targets (E218) and animates ellipse rx/ry and all primitive properties") {
    SUBCASE("unknown target node and unsupported property emit E218") {
        TempProject tmp("e218_tracks");
        tmp.write_file("project.toon", "name: t\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: seg
    type: line
    x1: 0px
    y1: 0px
    x2: 50px
    y2: 0px
timeline:
  duration: 1.0s
  tracks:
    - target: ghost.x
      keyframes[2]{time,value,ease}:
        0.0s,0px,linear
        1.0s,10px,linear
    - target: seg.fill
      keyframes[2]{time,value,ease}:
        0.0s,#000000,linear
        1.0s,#ffffff,linear
)");
        auto loaded = loader::load_project(tmp.path);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());
        auto res = eval::evaluate_project(loaded.value());
        CHECK_FALSE(res.ok());
        const std::string err_str = res.diagnostics().format_all();
        CHECK(err_str.find("E218") != std::string::npos);
        CHECK(err_str.find("ghost") != std::string::npos);
        CHECK(err_str.find("not animatable on 'line'") != std::string::npos);
    }

    SUBCASE("ellipse rx/ry/fill and line stroke.width animate cleanly") {
        TempProject tmp("ellipse_anim");
        tmp.write_file("project.toon", "name: e\nentries:\n  default: @art/main\n");
        tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: ring
    type: ellipse
    rx: 10px
    ry: 5px
    fill: #000000
  - id: seg
    type: line
    x1: 0px
    y1: 0px
    x2: 50px
    y2: 0px
    stroke: { color: #111111, width: 1px }
timeline:
  duration: 1.0s
  tracks:
    - target: ring.rx
      keyframes[2]{time,value,ease}:
        0.0s,10px,linear
        1.0s,50px,linear
    - target: ring.ry
      keyframes[2]{time,value,ease}:
        0.0s,5px,linear
        1.0s,25px,linear
    - target: seg.stroke.width
      keyframes[2]{time,value,ease}:
        0.0s,1px,linear
        1.0s,9px,linear
)");
        auto loaded = loader::load_project(tmp.path);
        INFO(loaded.diagnostics().format_all());
        REQUIRE(loaded.ok());

        eval::EvalOptions o;
        o.time_sec = 0.5;
        auto res = eval::evaluate_project(loaded.value(), o);
        INFO(res.diagnostics().format_all());
        REQUIRE(res.ok());

        const auto* e = std::get_if<eval::EvaluatedEllipse>(&res.value().find_by_id("ring")->payload);
        REQUIRE(e != nullptr);
        CHECK(e->rx == doctest::Approx(30.0));
        CHECK(e->ry == doctest::Approx(15.0));

        const auto* l = std::get_if<eval::EvaluatedLine>(&res.value().find_by_id("seg")->payload);
        REQUIRE(l != nullptr);
        REQUIRE(l->stroke.has_value());
        CHECK(l->stroke->width == doctest::Approx(5.0));
    }

    SUBCASE("Animatable-property parity: every SchemaRegistry (node_type, prop) pair alters output") {
        auto make_node_yaml = [](std::string_view ntype, std::string_view prop) -> std::string {
            if (ntype == "rect") return "  - id: n\n    type: rect\n    width: 20px\n    height: 20px\n    fill: #111111\n    stroke: { color: #111111, width: 1px, dash: [4px, 2px] }\n";
            if (ntype == "circle") return "  - id: n\n    type: circle\n    r: 10px\n    fill: #111111\n    stroke: { color: #111111, width: 1px, dash: [4px, 2px] }\n";
            if (ntype == "ellipse") return "  - id: n\n    type: ellipse\n    rx: 10px\n    ry: 5px\n    fill: #111111\n    stroke: { color: #111111, width: 1px, dash: [4px, 2px] }\n";
            if (ntype == "line") return "  - id: n\n    type: line\n    x1: 0px\n    y1: 0px\n    x2: 20px\n    y2: 0px\n    stroke: { color: #111111, width: 1px, dash: [4px, 2px] }\n";
            if (ntype == "polygon") return "  - id: n\n    type: polygon\n    points: [[0px, 0px], [20px, 0px], [10px, 20px]]\n    fill: #111111\n    stroke: { color: #111111, width: 1px, dash: [4px, 2px] }\n";
            if (ntype == "path") return "  - id: n\n    type: path\n    d: \"M 0 0 L 20 0 Z\"\n    fill: #111111\n    stroke: { color: #111111, width: 1px, dash: [4px, 2px] }\n";
            if (ntype == "text") {
                if (prop == "baseline_offset") {
                    return "  - id: n\n    type: text\n    content: \"A\"\n    path: \"M 0 50 L 100 50\"\n    fill: #111111\n";
                }
                return "  - id: n\n    type: text\n    content: \"A\"\n    fill: #111111\n    stroke: { color: #111111, width: 1px, dash: [4px, 2px] }\n";
            }
            if (ntype == "image") return "  - id: n\n    type: image\n    src: dummy.svg\n    width: 20px\n    height: 20px\n";
            if (ntype == "pattern") {
                if (prop == "step_x" || prop == "step_y") {
                    return "  - id: n\n    type: pattern\n    mode: linear\n    count: 3\n    step: [10px, 10px]\n    node: { type: circle, r: 4px, fill: #111111 }\n";
                }
                if (prop == "start_offset" || prop == "end_offset") {
                    return "  - id: n\n    type: pattern\n    mode: path\n    count: 3\n    path: \"M 0 0 L 100 0\"\n    start_offset: 0px\n    end_offset: 100px\n    node: { type: circle, r: 4px, fill: #111111 }\n";
                }
                return "  - id: n\n    type: pattern\n    mode: polar\n    count: 3\n    radius: 30px\n    start_angle: 0deg\n    sweep: 180deg\n    node: { type: circle, r: 4px, fill: #111111 }\n";
            }
            if (ntype == "polymesh") {
                return "  - id: n\n    type: polymesh\n    vertices[3]{id,x,y}:\n      a,0px,0px\n      b,20px,0px\n      c,10px,20px\n    faces[1]{vertices,fill}:\n      \"a b c\",#111111\n";
            }
            return "  - id: n\n    type: group\n    width: 20px\n    height: 20px\n";
        };
        auto kf_values = [](std::string_view prop) -> std::pair<std::string, std::string> {
            if (prop == "rotate" || prop == "start_angle" || prop == "sweep") {
                return {"0deg", "90deg"};
            }
            if (prop == "scale" || prop == "scale_x" || prop == "scale_y" ||
                prop == "line_height" || prop == "letter_spacing") {
                return {"1.0", "2.0"};
            }
            if (prop == "opacity") return {"0.2", "0.8"};
            if (prop == "fill" || prop == "stroke.color") return {"#102030", "#f0e0d0"};
            if (prop == "stroke.trim_start" || prop == "stroke.trim_end") return {"10%", "80%"};
            return {"10px", "50px"};
        };

        const auto pairs = schema::all_animatable_pairs();
        REQUIRE(!pairs.empty());
        for (const auto& entry : pairs) {
            const std::string_view ntype = entry.first;
            const std::string_view prop = entry.second;
            TempProject tmp("parity_" + std::string(ntype) + "_" + std::string(prop));
            tmp.write_file("project.toon", "name: parity\nentries:\n  default: @art/main\n");
            if (ntype == "image") {
                tmp.write_file("dummy.svg",
                               "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"20\" height=\"20\"/>");
            }
            const auto [v0, v1] = kf_values(prop);
            std::string scene_src = "kind: scene\nartboard:\n  width: 200px\n  height: 200px\nnodes:\n" +
                                    make_node_yaml(ntype, prop) +
                                    "timeline:\n  duration: 1.0s\n  tracks:\n    - target: n." +
                                    std::string(prop) +
                                    "\n      keyframes[2]{time,value,ease}:\n        0.0s," + v0 +
                                    ",linear\n        1.0s," + v1 + ",linear\n";
            tmp.write_file("art/main.toon", scene_src);
            auto loaded = loader::load_project(tmp.path);
            INFO("pair: " << ntype << "." << prop << "\n" << loaded.diagnostics().format_all());
            REQUIRE(loaded.ok());

            eval::EvalOptions o0, o1;
            o0.time_sec = 0.0;
            o1.time_sec = 1.0;
            auto r0 = eval::evaluate_project(loaded.value(), o0);
            auto r1 = eval::evaluate_project(loaded.value(), o1);
            INFO("pair: " << ntype << "." << prop << "\n" << r0.diagnostics().format_all()
                          << r1.diagnostics().format_all());
            REQUIRE(r0.ok());
            REQUIRE(r1.ok());

            const auto* n0 = r0.value().find_by_id("n");
            const auto* n1 = r1.value().find_by_id("n");
            REQUIRE(n0 != nullptr);
            REQUIRE(n1 != nullptr);

            bool changed = false;
            if (prop == "x" || prop == "y" || prop == "rotate" || prop == "scale" ||
                prop == "scale_x" || prop == "scale_y") {
                const auto& m0 = n0->local_transform;
                const auto& m1 = n1->local_transform;
                changed = (m0.e11 != m1.e11 || m0.e12 != m1.e12 || m0.e13 != m1.e13 ||
                           m0.e21 != m1.e21 || m0.e22 != m1.e22 || m0.e23 != m1.e23);
            } else if (prop == "opacity") {
                changed = (n0->opacity != n1->opacity);
            } else if (ntype == "pattern" &&
                       (prop == "radius" || prop == "start_angle" || prop == "sweep" ||
                        prop == "start_offset" || prop == "end_offset" || prop == "step_x" ||
                        prop == "step_y")) {
                const auto* c0 = r0.value().find_by_id("n.1");
                const auto* c1 = r1.value().find_by_id("n.1");
                const auto* e0 = r0.value().find_by_id("n.2");
                const auto* e1 = r1.value().find_by_id("n.2");
                REQUIRE(c0 != nullptr);
                REQUIRE(c1 != nullptr);
                REQUIRE(e0 != nullptr);
                REQUIRE(e1 != nullptr);
                changed = (c0->world_bounds.x != c1->world_bounds.x ||
                           c0->world_bounds.y != c1->world_bounds.y ||
                           e0->world_bounds.x != e1->world_bounds.x ||
                           e0->world_bounds.y != e1->world_bounds.y);
            } else if (prop == "start_offset" || prop == "baseline_offset" ||
                       prop == "line_height" || prop == "letter_spacing") {
                const auto* et0 = std::get_if<eval::EvaluatedText>(&n0->payload);
                const auto* et1 = std::get_if<eval::EvaluatedText>(&n1->payload);
                REQUIRE(et0 != nullptr);
                REQUIRE(et1 != nullptr);
                if (prop == "start_offset") changed = (et0->start_offset_px != et1->start_offset_px);
                else if (prop == "baseline_offset") {
                    REQUIRE(!et0->placed_glyphs.empty());
                    REQUIRE(!et1->placed_glyphs.empty());
                    changed = (et0->placed_glyphs[0].baseline_y != et1->placed_glyphs[0].baseline_y);
                }
                else if (prop == "line_height") changed = (et0->line_height != et1->line_height);
                else changed = (et0->letter_spacing != et1->letter_spacing);
            } else if (prop == "width" || prop == "height" || prop == "r") {
                changed = (n0->local_bounds.w != n1->local_bounds.w ||
                           n0->local_bounds.h != n1->local_bounds.h);
            } else if (prop == "rx" || prop == "ry") {
                if (const auto* er0 = std::get_if<eval::EvaluatedRect>(&n0->payload)) {
                    const auto* er1 = std::get_if<eval::EvaluatedRect>(&n1->payload);
                    changed = (er0->rx != er1->rx || er0->ry != er1->ry);
                } else if (const auto* ee0 = std::get_if<eval::EvaluatedEllipse>(&n0->payload)) {
                    const auto* ee1 = std::get_if<eval::EvaluatedEllipse>(&n1->payload);
                    changed = (ee0->rx != ee1->rx || ee0->ry != ee1->ry);
                } else if (const auto* eg0 = std::get_if<eval::EvaluatedGroup>(&n0->payload)) {
                    const auto* eg1 = std::get_if<eval::EvaluatedGroup>(&n1->payload);
                    changed = (eg0->rx != eg1->rx || eg0->ry != eg1->ry);
                }
            } else if (prop == "fill" || prop == "stroke.color" || prop == "stroke.width" ||
                       prop == "stroke.dash_offset" || prop == "stroke.trim_start" ||
                       prop == "stroke.trim_end") {
                auto extract_paint = [&](const eval::EvaluatedNode& nd)
                    -> std::pair<std::optional<eval::EvaluatedPaint>,
                                 std::optional<eval::EvaluatedStroke>> {
                    if (const auto* p = std::get_if<eval::EvaluatedRect>(&nd.payload)) return {p->fill, p->stroke};
                    if (const auto* p = std::get_if<eval::EvaluatedCircle>(&nd.payload)) return {p->fill, p->stroke};
                    if (const auto* p = std::get_if<eval::EvaluatedEllipse>(&nd.payload)) return {p->fill, p->stroke};
                    if (const auto* p = std::get_if<eval::EvaluatedLine>(&nd.payload)) return {std::nullopt, p->stroke};
                    if (const auto* p = std::get_if<eval::EvaluatedPolygon>(&nd.payload)) return {p->fill, p->stroke};
                    if (const auto* p = std::get_if<eval::EvaluatedPath>(&nd.payload)) return {p->fill, p->stroke};
                    if (const auto* p = std::get_if<eval::EvaluatedText>(&nd.payload)) return {p->fill, p->stroke};
                    return {std::nullopt, std::nullopt};
                };
                const auto [f0, s0] = extract_paint(*n0);
                const auto [f1, s1] = extract_paint(*n1);
                if (prop == "fill") changed = (f0 != f1);
                else if (prop == "stroke.color") changed = (s0 && s1 && !(s0->color == s1->color));
                else if (prop == "stroke.width") changed = (s0 && s1 && s0->width != s1->width);
                else if (prop == "stroke.trim_start") {
                    changed = (s0 && s1 && s0->trim_start != s1->trim_start);
                } else if (prop == "stroke.trim_end") {
                    changed = (s0 && s1 && s0->trim_end != s1->trim_end);
                } else {
                    changed = (s0 && s1 && s0->dash_offset != s1->dash_offset);
                }
            }
            CHECK_MESSAGE(changed, "animatable property had no effect: " << ntype << "." << prop);
        }
    }
}

TEST_CASE("Timeline animates gradient stops, angle, and freeform/mesh points, and rejects out-of-range E218") {
    TempProject tmp("grad_anim");
    tmp.write_file("project.toon", "name: ga\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: card
    type: rect
    width: 100px
    height: 100px
    fill:
      type: linear
      angle: 0deg
      stops[2]{offset,color}:
        0%,#000000
        100%,#0000ff
  - id: aurora
    type: rect
    width: 100px
    height: 100px
    fill:
      type: freeform
      points[2]{x,y,color}:
        10%,10%,#ff0000
        90%,90%,#0000ff
timeline:
  duration: 1.0s
  tracks:
    - target: card.fill.angle
      keyframes[2]{time,value,ease}:
        0.0s,0deg,linear
        1.0s,90deg,linear
    - target: card.fill.stops[0].color
      keyframes[2]{time,value,ease}:
        0.0s,#000000,linear
        1.0s,#ff0000,linear
    - target: aurora.fill.points[0].x
      keyframes[2]{time,value,ease}:
        0.0s,10%,linear
        1.0s,90%,linear
    - target: aurora.fill.points[1].color
      keyframes[2]{time,value,ease}:
        0.0s,#0000ff,linear
        1.0s,#00ff00,linear
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o0, o1;
    o0.time_sec = 0.0;
    o1.time_sec = 1.0;
    auto r0 = eval::evaluate_project(loaded.value(), o0);
    auto r1 = eval::evaluate_project(loaded.value(), o1);
    INFO(r0.diagnostics().format_all() << r1.diagnostics().format_all());
    REQUIRE(r0.ok());
    REQUIRE(r1.ok());

    const auto* lg0 = std::get_if<eval::EvaluatedLinearGradient>(
        &std::get<eval::EvaluatedRect>(r0.value().find_by_id("card")->payload).fill->value);
    const auto* lg1 = std::get_if<eval::EvaluatedLinearGradient>(
        &std::get<eval::EvaluatedRect>(r1.value().find_by_id("card")->payload).fill->value);
    REQUIRE(lg0 != nullptr);
    REQUIRE(lg1 != nullptr);
    CHECK(lg0->stops[0].color.r == 0);
    CHECK(lg1->stops[0].color.r == 255);
    CHECK(lg0->x2 == doctest::Approx(100.0));
    CHECK(lg1->y2 == doctest::Approx(100.0));

    const auto* fg0 = std::get_if<eval::EvaluatedFreeformGradient>(
        &std::get<eval::EvaluatedRect>(r0.value().find_by_id("aurora")->payload).fill->value);
    const auto* fg1 = std::get_if<eval::EvaluatedFreeformGradient>(
        &std::get<eval::EvaluatedRect>(r1.value().find_by_id("aurora")->payload).fill->value);
    REQUIRE(fg0 != nullptr);
    REQUIRE(fg1 != nullptr);
    CHECK(fg0->points[0].x == doctest::Approx(10.0));
    CHECK(fg1->points[0].x == doctest::Approx(90.0));
    CHECK(fg1->points[1].color.g == 255);

    // Out-of-range stop index must emit E218
    TempProject bad("grad_anim_bad");
    bad.write_file("project.toon", "name: gab\nentries:\n  default: @art/main\n");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: card
    type: rect
    width: 50px
    height: 50px
    fill:
      type: linear
      stops[2]{offset,color}:
        0%,#000000
        100%,#ffffff
timeline:
  duration: 1.0s
  tracks:
    - target: card.fill.stops[5].color
      keyframes[2]{time,value,ease}:
        0.0s,#000000,linear
        1.0s,#ffffff,linear
)");
    auto bad_loaded = loader::load_project(bad.path);
    REQUIRE(bad_loaded.ok());
    auto bad_eval = eval::evaluate_project(bad_loaded.value());
    CHECK_FALSE(bad_eval.ok());
    CHECK(bad_eval.diagnostics().format_all().find("E218") != std::string::npos);
}

TEST_CASE("Timeline animates image-fill pan/zoom/rotate, stroke.dash_offset, effects[i], and clip/mask nodes") {
    TempProject tmp("stage11_anim");
    tmp.write_file("project.toon", "name: s11a\nentries:\n  default: @art/main\n");
    tmp.write_file("assets/pic.svg",
                   "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" height=\"100\"/>");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: frame
    type: circle
    r: 60px
    fill:
      type: image
      src: @assets/pic.svg
      offset: [0px, 0px]
      scale: 1.0
      rotate: 0deg
    stroke:
      color: #ffffff
      width: 2px
      dash: [6px, 4px]
      dash_offset: 0px
    clip:
      id: moving_clip
      type: rect
      x: 0px
      y: 0px
      width: 80px
      height: 80px
    effects:
      - type: outer_glow
        color: #ff0000
        blur: 4px
        opacity: 0.2
timeline:
  duration: 1.0s
  tracks:
    - target: frame.fill.offset_x
      keyframes[2]{time,value,ease}:
        0.0s,0px,linear
        1.0s,20px,linear
    - target: frame.fill.scale
      keyframes[2]{time,value,ease}:
        0.0s,1.0,linear
        1.0s,1.5,linear
    - target: frame.stroke.dash_offset
      keyframes[2]{time,value,ease}:
        0.0s,0px,linear
        1.0s,10px,linear
    - target: frame.effects[0].blur
      keyframes[2]{time,value,ease}:
        0.0s,4px,linear
        1.0s,20px,linear
    - target: moving_clip.x
      keyframes[2]{time,value,ease}:
        0.0s,0px,linear
        1.0s,30px,linear
)");
    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o1;
    o1.time_sec = 1.0;
    auto r1 = eval::evaluate_project(loaded.value(), o1);
    INFO(r1.diagnostics().format_all());
    REQUIRE(r1.ok());

    const auto* fr = r1.value().find_by_id("frame");
    REQUIRE(fr != nullptr);
    const auto& cir = std::get<eval::EvaluatedCircle>(fr->payload);
    const auto* imgf = std::get_if<eval::EvaluatedImageFill>(&cir.fill->value);
    REQUIRE(imgf != nullptr);
    CHECK(imgf->offset_x == doctest::Approx(20.0));
    CHECK(imgf->scale == doctest::Approx(1.5));
    CHECK(cir.stroke->dash_offset == doctest::Approx(10.0));
    REQUIRE(fr->effects.size() == 1);
    CHECK(std::get<eval::EvaluatedOuterGlow>(fr->effects[0].value).blur == doctest::Approx(20.0));
    REQUIRE(fr->clip_node != nullptr);
    CHECK(fr->clip_node->local_transform.e13 == doctest::Approx(30.0));
}

TEST_CASE("Timeline animates Stage 14 pattern parameters, per-instance properties, and polymesh vertices") {
    TempProject tmp("stage14_anim");
    tmp.write_file("project.toon", "name: s14anim\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: shards
    type: pattern
    mode: polar
    x: 200px
    y: 200px
    count: 4
    radius: 50px
    start_angle: 0deg
    sweep: 360deg
    node:
      type: circle
      r: 8px
      fill: #ff4488

  - id: gem
    type: polymesh
    vertices[4]{id,x,y}:
      top,200px,40px
      left,120px,160px
      right,280px,160px
      bot,200px,280px
    faces[2]{vertices,fill}:
      "top left right",#ff4488
      "left bot right",#8822ff

timeline:
  duration: 1.0s
  tracks:
    - target: shards.radius
      keyframes[2]{time,value,ease}:
        0.0s,50px,linear
        1.0s,150px,linear
    - target: shards.1.opacity
      keyframes[2]{time,value,ease}:
        0.0s,0.2,linear
        1.0s,1.0,linear
    - target: gem.vertices.top.y
      keyframes[2]{time,value,ease}:
        0.0s,40px,linear
        1.0s,120px,linear
)");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o0, o1;
    o0.time_sec = 0.0;
    o1.time_sec = 1.0;
    auto r0 = eval::evaluate_project(loaded.value(), o0);
    auto r1 = eval::evaluate_project(loaded.value(), o1);
    INFO(r0.diagnostics().format_all() << r1.diagnostics().format_all());
    REQUIRE(r0.ok());
    REQUIRE(r1.ok());

    // 1. shards.radius explodes outward from 50 -> 150
    const auto* s0_t0 = r0.value().find_by_id("shards.0");
    const auto* s0_t1 = r1.value().find_by_id("shards.0");
    REQUIRE(s0_t0 != nullptr);
    REQUIRE(s0_t1 != nullptr);
    CHECK(s0_t1->world_bounds.x > s0_t0->world_bounds.x + 80.0);

    // 2. Per-instance shards.1.opacity animates 0.2 -> 1.0
    const auto* s1_t0 = r0.value().find_by_id("shards.1");
    const auto* s1_t1 = r1.value().find_by_id("shards.1");
    REQUIRE(s1_t0 != nullptr);
    REQUIRE(s1_t1 != nullptr);
    CHECK(s1_t0->opacity == doctest::Approx(0.2));
    CHECK(s1_t1->opacity == doctest::Approx(1.0));

    // 3. gem.vertices.top.y moves 40 -> 120 watertightly
    const auto& f0_t0 = std::get<eval::EvaluatedPolygon>(r0.value().find_by_id("gem.face_0")->payload);
    const auto& f0_t1 = std::get<eval::EvaluatedPolygon>(r1.value().find_by_id("gem.face_0")->payload);
    CHECK(f0_t0.points[0].y == doctest::Approx(40.0));
    CHECK(f0_t1.points[0].y == doctest::Approx(120.0));

    // 4. Unknown polymesh vertex in timeline emits E218
    TempProject bad("stage14_anim_bad");
    bad.write_file("project.toon", "name: bad\nentries:\n  default: @art/main\n");
    bad.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: gem
    type: polymesh
    vertices[3]{id,x,y}:
      a,0px,0px
      b,50px,0px
      c,25px,50px
    faces[1]{vertices,fill}:
      "a b c",#ff0000
timeline:
  duration: 1.0s
  tracks:
    - target: gem.vertices.missing.x
      keyframes[2]{time,value,ease}:
        0.0s,0px,linear
        1.0s,10px,linear
)");
    auto bad_loaded = loader::load_project(bad.path);
    REQUIRE(bad_loaded.ok());
    auto bad_res = eval::evaluate_project(bad_loaded.value());
    CHECK_FALSE(bad_res.ok());
    CHECK(bad_res.diagnostics().format_all().find("E218") != std::string::npos);

    // 5. Unqualified nested dotted target emits E218 with full qualified suggestion
    TempProject nested("stage14_anim_nested_e218");
    nested.write_file("project.toon", "name: nested\nentries:\n  default: @art/main\n");
    nested.write_file("art/main.toon", R"(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: vine_group
    type: group
    nodes:
      - id: leaves
        type: pattern
        mode: linear
        count: 3
        step: [20px, 0px]
        node:
          type: circle
          r: 5px
          fill: #00aa44
timeline:
  duration: 1.0s
  tracks:
    - target: leaves.1.opacity
      keyframes[2]{time,value,ease}:
        0.0s,0.2,linear
        1.0s,1.0,linear
)");
    auto nested_loaded = loader::load_project(nested.path);
    REQUIRE(nested_loaded.ok());
    auto nested_res = eval::evaluate_project(nested_loaded.value());
    CHECK_FALSE(nested_res.ok());
    const std::string nested_err = nested_res.diagnostics().format_all();
    CHECK(nested_err.find("E218") != std::string::npos);
    CHECK(nested_err.find("vine_group.leaves.1") != std::string::npos);
}

TEST_CASE("Stage 15: additive $base keyframe expressions work across pattern overrides, polymesh, colors, and effects") {
    TempProject tmp("stage15_base_anim");
    tmp.write_file("project.toon", "name: s15base\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 400px
  height: 300px
nodes:
  - id: leaves
    type: pattern
    mode: path
    count: 3
    path: "M 20 100 L 220 100"
    align_rotation: true
    overrides:
      1:
        rotate: -42deg
    node:
      type: rect
      width: 20px
      height: 10px
      rotate: "pow(-1, $i) * 30deg"
      fill: #336699

  - id: box
    type: rect
    x: 40px
    y: 20px
    width: 50px
    height: 30px
    fill: #404040
    effects:
      - type: blur
        sigma: 4px

  - id: mesh
    type: polymesh
    vertices[3]{id,x,y}:
      top,200px,40px
      left,160px,120px
      right,240px,120px
    faces[1]{vertices,fill}:
      "top left right",#cc3355

timeline:
  duration: 1.0s
  tracks:
    - target: leaves.0.rotate
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,"$base + 15deg",linear
    - target: leaves.1.rotate
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,"$base + 12deg",linear
    - target: box.x
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,"$base + 60px",linear
    - target: box.fill
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,"lighten($base, 0.25)",linear
    - target: box.effects[0].sigma
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,"$base * 3",linear
    - target: mesh.vertices.top.y
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,"$base + 30px",linear
)TOON");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o0;
    o0.time_sec = 0.0;
    auto r0 = eval::evaluate_project(loaded.value(), o0);
    INFO(r0.diagnostics().format_all());
    REQUIRE(r0.ok());

    eval::EvalOptions o1;
    o1.time_sec = 1.0;
    auto r1 = eval::evaluate_project(loaded.value(), o1);
    INFO(r1.diagnostics().format_all());
    REQUIRE(r1.ok());

    auto rot_of = [](const eval::EvaluatedNode* n) -> double {
        REQUIRE(n != nullptr);
        return std::atan2(n->local_transform.e21, n->local_transform.e11) * 180.0 / 3.14159265358979323846;
    };

    // leaves.0: prototype rotate = pow(-1, 0) * 30deg = +30deg -> +45deg at t=1
    CHECK(rot_of(r0.value().find_by_id("leaves.0")) == doctest::Approx(30.0).epsilon(0.05));
    CHECK(rot_of(r1.value().find_by_id("leaves.0")) == doctest::Approx(45.0).epsilon(0.05));

    // leaves.1: override rotate = -42deg -> -30deg at t=1
    CHECK(rot_of(r0.value().find_by_id("leaves.1")) == doctest::Approx(-42.0).epsilon(0.05));
    CHECK(rot_of(r1.value().find_by_id("leaves.1")) == doctest::Approx(-30.0).epsilon(0.05));

    // box.x: 40 -> 100
    CHECK(r0.value().find_by_id("box")->world_bounds.x == doctest::Approx(40.0));
    CHECK(r1.value().find_by_id("box")->world_bounds.x == doctest::Approx(100.0));

    // box.fill: #404040 lightened by 0.25 at t=1
    const auto& bf0 = std::get<eval::EvaluatedRect>(r0.value().find_by_id("box")->payload).fill;
    const auto& bf1 = std::get<eval::EvaluatedRect>(r1.value().find_by_id("box")->payload).fill;
    REQUIRE(bf0.has_value());
    REQUIRE(bf1.has_value());
    CHECK(bf0->as_solid()->r == 0x40);
    CHECK(bf1->as_solid()->r > 0x70);

    // box.effects[0].sigma: 4px -> 12px
    const auto& be0 = std::get<eval::EvaluatedBlur>(r0.value().find_by_id("box")->effects[0].value);
    const auto& be1 = std::get<eval::EvaluatedBlur>(r1.value().find_by_id("box")->effects[0].value);
    CHECK(be0.sigma == doctest::Approx(4.0));
    CHECK(be1.sigma == doctest::Approx(12.0));

    // mesh.vertices.top.y: 40px -> 70px
    const auto& mf0 = std::get<eval::EvaluatedPolygon>(r0.value().find_by_id("mesh.face_0")->payload);
    const auto& mf1 = std::get<eval::EvaluatedPolygon>(r1.value().find_by_id("mesh.face_0")->payload);
    CHECK(mf0.points[0].y == doctest::Approx(40.0));
    CHECK(mf1.points[0].y == doctest::Approx(70.0));

    // $base on a fill track when node has no solid fill emits E301 cleanly
    TempProject nobase("stage15_base_missing_fill");
    nobase.write_file("project.toon", "name: nb\nentries:\n  default: @art/main\n");
    nobase.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 100px
  height: 100px
nodes:
  - id: empty_box
    type: rect
    width: 20px
    height: 20px
timeline:
  duration: 1.0s
  tracks:
    - target: empty_box.fill
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        1.0s,#ff0000,linear
)TOON");
    auto nb_loaded = loader::load_project(nobase.path);
    REQUIRE(nb_loaded.ok());
    auto nb_res = eval::evaluate_project(nb_loaded.value());
    CHECK_FALSE(nb_res.ok());
    CHECK(nb_res.diagnostics().format_all().find("E301") != std::string::npos);
}

TEST_CASE("Stage 18 Animation: path points.*, deform[i].*, $time/$progress, and strict E218 checks") {
    TempProject tmp("stage18_anim");
    tmp.write_file("project.toon", "name: s18anim\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 400px
  height: 400px
nodes:
  - id: vine
    type: path
    curve: smooth
    points[3]{id,x,y}:
      p0,100px,0px
      p1,100px,100px
      p2,100px,200px
    deform:
      - type: sway
        amplitude: 0px
        anchor: start
        axis: x
  - id: blossoms
    type: pattern
    mode: path
    count: 2
    path: #vine
    node:
      type: circle
      r: 4px
      fill: #ff88aa
  - id: dot
    type: circle
    x: "50px + $progress * 100px"
    y: "20px + $time * 10px"
    r: 5px
    fill: #ffffff
  - id: warp_box
    type: rect
    width: 100px
    height: 100px
    fill: #4488ff
    deform:
      - type: lattice
        rows: 2
        cols: 2
        interpolation: linear
        points[4]{id,x,y}:
          tl,0px,0px
          tr,100px,0px
          bl,0px,100px
          br,100px,100px
timeline:
  duration: 2.0s
  tracks:
    - target: vine.points.p2.x
      keyframes[2]{time,value,ease}:
        0.0s,"$base",linear
        2.0s,"$base + 30px",linear
    - target: vine.deform[0].amplitude
      keyframes[2]{time,value,ease}:
        0.0s,0px,linear
        2.0s,20px,linear
    - target: warp_box.deform[0].points.br.x
      keyframes[2]{time,value,ease}:
        0.0s,100px,linear
        2.0s,160px,linear
)TOON");

    auto loaded = loader::load_project(tmp.path);
    INFO(loaded.diagnostics().format_all());
    REQUIRE(loaded.ok());

    eval::EvalOptions o0;
    o0.time_sec = 0.0;
    auto r0 = eval::evaluate_project(loaded.value(), o0);
    INFO(r0.diagnostics().format_all());
    REQUIRE(r0.ok());

    eval::EvalOptions o1;
    o1.time_sec = 2.0;
    auto r1 = eval::evaluate_project(loaded.value(), o1);
    INFO(r1.diagnostics().format_all());
    REQUIRE(r1.ok());

    // At t=0: vine tip x=100; at t=2: p2.x=130 + sway(20)=150, and blossoms.1 follows live!
    CHECK(r0.value().find_by_id("blossoms.1")->path_sample->world_point.x ==
          doctest::Approx(100.0).epsilon(0.5));
    CHECK(r1.value().find_by_id("blossoms.1")->path_sample->world_point.x ==
          doctest::Approx(150.0).epsilon(1.0));

    // $progress and $time drive dot position
    CHECK(r0.value().find_by_id("dot")->world_bounds.x == doctest::Approx(50.0));
    CHECK(r1.value().find_by_id("dot")->world_bounds.x == doctest::Approx(150.0));
    CHECK(r1.value().find_by_id("dot")->world_bounds.y == doctest::Approx(40.0));

    // Lattice control point br.x animated from 100 -> 160
    CHECK(r0.value().find_by_id("warp_box")->world_bounds.w == doctest::Approx(100.0).epsilon(0.5));
    CHECK(r1.value().find_by_id("warp_box")->world_bounds.w == doctest::Approx(160.0).epsilon(1.0));

    // Strict E218 checks for unknown path point / bad deform index / bad deform field
    TempProject bad("stage18_anim_e218");
    bad.write_file("project.toon", "name: b18\nentries:\n  default: @art/main\n");
    bad.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: p
    type: path
    points[2]{id,x,y}:
      a,0px,0px
      b,50px,50px
    deform:
      - type: sway
        amplitude: 10px
timeline:
  duration: 1.0s
  tracks:
    - target: p.points.missing.x
      keyframes[2]{time,value}:
        0s,0px
        1s,10px
    - target: p.deform[0].angle
      keyframes[2]{time,value}:
        0s,0deg
        1s,20deg
    - target: p.deform[3].amplitude
      keyframes[2]{time,value}:
        0s,0px
        1s,10px
)TOON");
    auto bl = loader::load_project(bad.path);
    REQUIRE(bl.ok());
    auto br = eval::evaluate_project(bl.value());
    CHECK_FALSE(br.ok());
    const std::string bmsg = br.diagnostics().format_all();
    CHECK(bmsg.find("unknown path point 'missing'") != std::string::npos);
    CHECK(bmsg.find("is not valid for sway deform[0]") != std::string::npos);
    CHECK(bmsg.find("deform index 3 out of range") != std::string::npos);
}

TEST_CASE("Stage 20 animates halftone, hatch, and grain tracks including $base") {
    TempProject tmp("stage20_anim");
    tmp.write_file("project.toon", "name: s20a\nentries:\n  default: @art/main\n");
    tmp.write_file("art/main.toon", R"TOON(kind: scene
artboard:
  width: 200px
  height: 200px
nodes:
  - id: dots
    type: rect
    width: 100px
    height: 100px
    fill:
      type: halftone
      color: #000000
      spacing: 10px
      angle: 0deg
      radius: 2px
    effects:
      - type: grain
        amount: 0.2
        seed: 10
  - id: lines
    type: rect
    x: 100px
    width: 100px
    height: 100px
    fill:
      type: hatch
      color: #111111
      spacing: 8px
      line_width: 1px
      angle: 30deg
timeline:
  duration: 1.0s
  tracks:
    - target: dots.fill.angle
      keyframes[2]{time,value}:
        0s,$base
        1s,"$base + 90deg"
    - target: dots.fill.spacing
      keyframes[2]{time,value}:
        0s,$base
        1s,20px
    - target: dots.fill.radius
      keyframes[2]{time,value}:
        0s,$base
        1s,6px
    - target: dots.fill.color
      keyframes[2]{time,value}:
        0s,#000000
        1s,#ff0000
    - target: dots.effects[0].amount
      keyframes[2]{time,value}:
        0s,$base
        1s,0.8
    - target: dots.effects[0].seed
      keyframes[2]{time,value}:
        0s,10
        1s,20
    - target: lines.fill.line_width
      keyframes[2]{time,value}:
        0s,$base
        1s,5px
)TOON");
    auto l = loader::load_project(tmp.path);
    REQUIRE(l.ok());
    eval::EvalOptions o;
    o.time_sec = 0.5;
    auto ev = eval::evaluate_project(l.value(), o);
    INFO(ev.diagnostics().format_all());
    REQUIRE(ev.ok());

    const auto* dots = ev.value().find_by_id("dots");
    REQUIRE(dots != nullptr);
    const auto* dr = std::get_if<eval::EvaluatedRect>(&dots->payload);
    REQUIRE(dr != nullptr);
    REQUIRE(dr->fill.has_value());
    const auto* hf = std::get_if<eval::EvaluatedHalftoneFill>(&dr->fill->value);
    REQUIRE(hf != nullptr);
    CHECK(hf->angle_deg == doctest::Approx(45.0));
    CHECK(hf->spacing == doctest::Approx(15.0));
    CHECK(hf->radius == doctest::Approx(4.0));
    CHECK(hf->color.r > 120);

    REQUIRE(dots->effects.size() == 1);
    const auto* gr = std::get_if<eval::EvaluatedGrain>(&dots->effects[0].value);
    REQUIRE(gr != nullptr);
    CHECK(gr->amount == doctest::Approx(0.5));
    CHECK(gr->seed == 15);

    const auto* lines = ev.value().find_by_id("lines");
    REQUIRE(lines != nullptr);
    const auto* lr = std::get_if<eval::EvaluatedRect>(&lines->payload);
    REQUIRE(lr != nullptr);
    REQUIRE(lr->fill.has_value());
    const auto* ht = std::get_if<eval::EvaluatedHatchFill>(&lr->fill->value);
    REQUIRE(ht != nullptr);
    CHECK(ht->line_width == doctest::Approx(3.0));
}
