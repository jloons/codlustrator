#include "cli/app.h"
#include "eval/animation.h"
#include "eval/evaluator.h"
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

using namespace codelustrator;

namespace {

std::filesystem::path examples_dir() {
    return std::filesystem::path(CODELUSTRATOR_EXAMPLES_DIR);
}

int invoke_cli(const std::vector<std::string>& args, std::string& out_str, std::string& err_str) {
    std::vector<const char*> argv;
    argv.reserve(args.size() + 1);
    argv.push_back("codelustrator");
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
        path = std::filesystem::temp_directory_path() / ("codelustrator_anim_" + name);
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
    CHECK(c1->fill->r > c0->fill->r);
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
