#include "pkg/import_resolver.h"

#include <doctest.h>

using namespace codelustrator;
using namespace codelustrator::pkg;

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
