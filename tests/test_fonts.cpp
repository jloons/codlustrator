#include "fonts/font_resolver.h"
#include "fonts/sfnt_reader.h"

#include <doctest.h>
#include <filesystem>

using namespace codelustrator;
using namespace codelustrator::fonts;

TEST_CASE("FontResolver scans real host TTF and OTF system fonts and emits portability warning") {
    FontResolver resolver;
    SourceSpan sp{"fonts/typography.toon", 3, 1, 7};

    // Regular weight (400)
    auto reg = resolver.resolve_system_font("DejaVu Sans", 400, false, sp, false);
    INFO(reg.diagnostics().format_all());
    REQUIRE(reg.ok());
    CHECK(reg.value().is_system_font);
    CHECK(std::filesystem::exists(reg.value().file_path));
    CHECK(reg.value().weight == 400);
    CHECK(reg.diagnostics().warning_count() == 1);
    CHECK(reg.diagnostics().items()[0].code == "W310");

    // Bold weight (700)
    auto bold = resolver.resolve_system_font("DejaVu Sans", 700, false, sp, false);
    REQUIRE(bold.ok());
    CHECK(bold.value().weight == 700);
    CHECK(bold.value().file_path != reg.value().file_path);

    // Strict mode promotes system font usage to an error (E312).
    auto strict_res = resolver.resolve_system_font("DejaVu Sans", 400, false, sp, true);
    CHECK_FALSE(strict_res.ok());
    CHECK(strict_res.diagnostics().items()[0].code == "E312");

    // Missing font family returns E311.
    auto missing = resolver.resolve_system_font("NoSuchFontFamilyXYZ", 400, false, sp, false);
    CHECK_FALSE(missing.ok());
    CHECK(missing.diagnostics().items()[0].code == "E311");
}

TEST_CASE("SFNT reader parses real OTF font file if present and file-font errors on missing path") {
    FontResolver resolver;
    SourceSpan sp{"fonts/custom.toon", 2, 1, 5};

    auto bad_file = resolver.resolve_file_font("/tmp", "definitely_missing_font.ttf", sp);
    CHECK_FALSE(bad_file.ok());
    CHECK(bad_file.diagnostics().items()[0].code == "E310");

    const std::filesystem::path otf_path =
        "/usr/share/fonts/opentype/urw-base35/NimbusSans-Regular.otf";
    if (std::filesystem::exists(otf_path)) {
        auto meta = read_sfnt_metadata(otf_path);
        REQUIRE(meta.has_value());
        CHECK_FALSE(meta->family.empty());
        CHECK(meta->weight >= 100);
    }
}
