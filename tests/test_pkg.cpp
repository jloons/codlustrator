#include "pkg/import_resolver.h"

#include <doctest.h>

using namespace codlustrator;
using namespace codlustrator::pkg;

TEST_CASE("pkg parses @project, project resources, and @dep_alias references") {
    const std::vector<std::string> deps = {"flyerlib", "icons"};
    SourceSpan sp{"art/main.toon", 1, 1, 1};

    auto r0 = parse_at_ref("@project.palette", deps, sp);
    REQUIRE(r0.ok());
    CHECK(r0.value().kind == RefKind::ProjectDefaultPalette);

    auto r1 = parse_at_ref("@palettes/neon-night.accent", deps, sp);
    REQUIRE(r1.ok());
    CHECK(r1.value().package_alias.empty());
    CHECK(r1.value().kind == RefKind::Palette);
    CHECK(r1.value().resource_id == "neon-night");
    CHECK(r1.value().member == "accent");

    auto r2 = parse_at_ref("@flyerlib/components/star-badge", deps, sp);
    REQUIRE(r2.ok());
    CHECK(r2.value().package_alias == "flyerlib");
    CHECK(r2.value().kind == RefKind::Graphic);
    CHECK(r2.value().resource_id == "components/star-badge");

    auto r_bad = parse_at_ref("@unknown/components/x", deps, sp);
    CHECK_FALSE(r_bad.ok());
    CHECK(r_bad.diagnostics().items()[0].code == "E320");
}

TEST_CASE("pkg resolves relative graphic imports and blocks art-root traversal escape") {
    SourceSpan sp{"art/templates/event-flyer.toon", 10, 5, 10};

    auto ok1 = resolve_relative_graphic("concert-flyer", "./templates/event-flyer.toon", sp);
    REQUIRE(ok1.ok());
    CHECK(ok1.value() == "templates/event-flyer");

    auto ok2 = resolve_relative_graphic("templates/event-flyer", "../components/badge.toon", sp);
    REQUIRE(ok2.ok());
    CHECK(ok2.value() == "components/badge");

    auto escape = resolve_relative_graphic("concert-flyer", "../outside.toon", sp);
    CHECK_FALSE(escape.ok());
    CHECK(escape.diagnostics().items()[0].code == "E321");
}

TEST_CASE("pkg parses @assets/ and @dep/assets/ preserving file extension and guards contained paths") {
    const std::vector<std::string> deps = {"brand"};
    SourceSpan sp{"art/main.toon", 1, 1, 1};

    auto a1 = parse_at_ref("@assets/photos/hero.jpg", deps, sp);
    REQUIRE(a1.ok());
    CHECK(a1.value().kind == RefKind::Asset);
    CHECK(a1.value().package_alias.empty());
    CHECK(a1.value().resource_id == "photos/hero.jpg");

    auto a2 = parse_at_ref("@brand/assets/logo.svg", deps, sp);
    REQUIRE(a2.ok());
    CHECK(a2.value().kind == RefKind::Asset);
    CHECK(a2.value().package_alias == "brand");
    CHECK(a2.value().resource_id == "logo.svg");

    const std::filesystem::path root = std::filesystem::temp_directory_path() / "codl_jail_test";
    auto ok_p = resolve_contained_path(root / "assets", "sub/img.png", root, sp);
    REQUIRE(ok_p.ok());

    auto esc_p = resolve_contained_path(root / "assets", "../../etc/passwd", root, sp);
    CHECK_FALSE(esc_p.ok());
    CHECK(esc_p.diagnostics().items()[0].code == "E321");

    auto abs_p = resolve_contained_path(root / "assets", "/etc/passwd", root, sp);
    CHECK_FALSE(abs_p.ok());
    CHECK(abs_p.diagnostics().items()[0].code == "E321");
}

TEST_CASE("pkg parses @std/brushes, @brushes, and @dep/brushes references") {
    const std::vector<std::string> deps = {"lib"};
    SourceSpan sp{"art/main.toon", 1, 1, 1};

    auto b_std = parse_at_ref("@std/brushes/gpen", deps, sp);
    REQUIRE(b_std.ok());
    CHECK(b_std.value().package_alias == "std");
    CHECK(b_std.value().kind == RefKind::Brush);
    CHECK(b_std.value().resource_id == "gpen");

    auto b_local = parse_at_ref("@brushes/ink/custom", deps, sp);
    REQUIRE(b_local.ok());
    CHECK(b_local.value().package_alias.empty());
    CHECK(b_local.value().kind == RefKind::Brush);
    CHECK(b_local.value().resource_id == "ink/custom");

    auto b_ext = parse_at_ref("@brushes/gpen.toon", deps, sp);
    REQUIRE(b_ext.ok());
    CHECK(b_ext.value().package_alias.empty());
    CHECK(b_ext.value().kind == RefKind::Brush);
    CHECK(b_ext.value().resource_id == "gpen");

    auto b_dep = parse_at_ref("@lib/brushes/dry_brush", deps, sp);
    REQUIRE(b_dep.ok());
    CHECK(b_dep.value().package_alias == "lib");
    CHECK(b_dep.value().kind == RefKind::Brush);
    CHECK(b_dep.value().resource_id == "dry_brush");

    auto bad_std_sec = parse_at_ref("@std/styles/foo", deps, sp);
    CHECK_FALSE(bad_std_sec.ok());
    CHECK(bad_std_sec.diagnostics().items()[0].code == "E320");

    auto bad_std_empty = parse_at_ref("@std/brushes/", deps, sp);
    CHECK_FALSE(bad_std_empty.ok());
    CHECK(bad_std_empty.diagnostics().items()[0].code == "E320");
}
