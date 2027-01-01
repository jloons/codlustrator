#include "fonts/font_resolver.h"
#include "fonts/sfnt_reader.h"

#include <doctest.h>
#include <filesystem>

using namespace codlustrator;
using namespace codlustrator::fonts;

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
        auto vm = read_sfnt_vertical_metrics(otf_path);
        REQUIRE(vm.has_value());
        CHECK(vm->units_per_em > 0);
        CHECK(vm->cap_height > 0.0);
        auto cm = read_sfnt_cmap(otf_path);
        REQUIRE(cm.has_value());
        CHECK(cm->has_codepoint('A'));
    }
}

namespace {

void push_u16_be(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_u32_be(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

std::vector<uint8_t>
build_synthetic_sfnt(const std::vector<std::pair<uint32_t, std::vector<uint8_t>>>& tables) {
    std::vector<uint8_t> out;
    push_u32_be(out, 0x00010000u);
    push_u16_be(out, static_cast<uint16_t>(tables.size()));
    push_u16_be(out, 0);
    push_u16_be(out, 0);
    push_u16_be(out, 0);

    size_t offset = 12 + tables.size() * 16;
    for (const auto& [tag, body] : tables) {
        push_u32_be(out, tag);
        push_u32_be(out, 0);
        push_u32_be(out, static_cast<uint32_t>(offset));
        push_u32_be(out, static_cast<uint32_t>(body.size()));
        offset += body.size();
    }
    for (const auto& [tag, body] : tables) {
        (void)tag;
        out.insert(out.end(), body.begin(), body.end());
    }
    return out;
}

} // namespace

TEST_CASE("Stage 22: SFNT vertical metrics and cmap Format 4/12 parsing and bounds safety") {
    // Real host font check (DejaVu Sans)
    FontResolver resolver;
    auto dj = resolver.resolve_system_font("DejaVu Sans", 400, false, {"t", 1, 1, 1}, false);
    REQUIRE(dj.ok());
    auto dj_vm = read_sfnt_vertical_metrics(dj.value().file_path);
    REQUIRE(dj_vm.has_value());
    CHECK(dj_vm->units_per_em > 0);
    CHECK(dj_vm->hhea_ascent > 0);
    CHECK(dj_vm->cap_height > 0.0);
    CHECK(dj_vm->cap_height < static_cast<double>(dj_vm->hhea_ascent));
    auto dj_cm = read_sfnt_cmap(dj.value().file_path);
    REQUIRE(dj_cm.has_value());
    CHECK(dj_cm->has_codepoint('A'));
    CHECK(dj_cm->has_codepoint(0x00CDu)); // 'Í'
    CHECK_FALSE(dj_cm->has_codepoint(0x1F680u)); // rocket emoji absent in DejaVu Sans

    // Synthetic head + hhea + OS/2 v2 (explicit sCapHeight = 700)
    std::vector<uint8_t> head(20, 0);
    head[18] = 0x03;
    head[19] = 0xE8; // 1000 upm
    std::vector<uint8_t> hhea(10, 0);
    hhea[4] = 0x03;
    hhea[5] = 0x84; // ascent = 900
    hhea[6] = 0xFF;
    hhea[7] = 0x38; // descent = -200
    std::vector<uint8_t> os2_v2(90, 0);
    os2_v2[1] = 2; // version = 2
    os2_v2[88] = 0x02;
    os2_v2[89] = 0xBC; // sCapHeight = 700
    const auto sfnt_v2 = build_synthetic_sfnt({
        {0x68656164u, head},
        {0x68686561u, hhea},
        {0x4F532F32u, os2_v2},
    });
    auto vm_v2 = read_sfnt_vertical_metrics_from_bytes(sfnt_v2);
    REQUIRE(vm_v2.has_value());
    CHECK(vm_v2->has_os2_cap_height);
    CHECK(vm_v2->units_per_em == 1000);
    CHECK(vm_v2->hhea_ascent == 900);
    CHECK(vm_v2->hhea_descent == -200);
    CHECK(vm_v2->cap_height == doctest::Approx(700.0));

    // Synthetic OS/2 v1 -> fallback to 0.72 * hhea.ascent
    std::vector<uint8_t> os2_v1(90, 0);
    os2_v1[1] = 1; // version = 1
    os2_v1[88] = 0x02;
    os2_v1[89] = 0xBC;
    const auto sfnt_v1 = build_synthetic_sfnt({
        {0x68656164u, head},
        {0x68686561u, hhea},
        {0x4F532F32u, os2_v1},
    });
    auto vm_v1 = read_sfnt_vertical_metrics_from_bytes(sfnt_v1);
    REQUIRE(vm_v1.has_value());
    CHECK_FALSE(vm_v1->has_os2_cap_height);
    CHECK(vm_v1->cap_height == doctest::Approx(900.0 * 0.72));

    // Synthetic cmap Format 4: segment 0 (idRangeOffset=0, hole at glyph 0),
    // segment 1 (idRangeOffset!=0 referencing glyphIdArray), segment 2 (sentinel 0xFFFF).
    std::vector<uint8_t> fmt4;
    push_u16_be(fmt4, 4);    // format
    push_u16_be(fmt4, 0);    // length placeholder
    push_u16_be(fmt4, 0);    // language
    push_u16_be(fmt4, 6);    // segCountX2 (3 segments)
    push_u16_be(fmt4, 4);    // searchRange
    push_u16_be(fmt4, 1);    // entrySelector
    push_u16_be(fmt4, 2);    // rangeShift
    // endCode: 0x0043 ('C'), 0x0052 ('R'), 0xFFFF
    push_u16_be(fmt4, 0x0043);
    push_u16_be(fmt4, 0x0052);
    push_u16_be(fmt4, 0xFFFF);
    push_u16_be(fmt4, 0); // reservedPad
    // startCode: 0x0041 ('A'), 0x0050 ('P'), 0xFFFF
    push_u16_be(fmt4, 0x0041);
    push_u16_be(fmt4, 0x0050);
    push_u16_be(fmt4, 0xFFFF);
    // idDelta: -0x0042 (so 'B'=0x42 maps to glyph 0 hole!), 0, 1
    push_u16_be(fmt4, static_cast<uint16_t>(-0x0042));
    push_u16_be(fmt4, 0);
    push_u16_be(fmt4, 1);
    // idRangeOffset: 0, 4 (points past segment 2's slot directly into glyphIdArray), 0
    push_u16_be(fmt4, 0);
    push_u16_be(fmt4, 4);
    push_u16_be(fmt4, 0);
    // glyphIdArray for [0x50, 0x51, 0x52]: [10, 0, 12]
    push_u16_be(fmt4, 10);
    push_u16_be(fmt4, 0);
    push_u16_be(fmt4, 12);
    fmt4[2] = static_cast<uint8_t>((fmt4.size() >> 8) & 0xFFu);
    fmt4[3] = static_cast<uint8_t>(fmt4.size() & 0xFFu);

    std::vector<uint8_t> cmap4;
    push_u16_be(cmap4, 0);  // version
    push_u16_be(cmap4, 1);  // numTables
    push_u16_be(cmap4, 3);  // platformID (Windows)
    push_u16_be(cmap4, 1);  // encodingID (Unicode BMP)
    push_u32_be(cmap4, 12); // subtable offset
    cmap4.insert(cmap4.end(), fmt4.begin(), fmt4.end());

    const auto sfnt_c4 = build_synthetic_sfnt({{0x636D6170u, cmap4}});
    auto c4 = read_sfnt_cmap_from_bytes(sfnt_c4);
    REQUIRE(c4.has_value());
    CHECK(c4->has_codepoint('A'));
    CHECK_FALSE(c4->has_codepoint('B')); // glyph 0 hole
    CHECK(c4->has_codepoint('C'));
    CHECK(c4->has_codepoint('P'));
    CHECK_FALSE(c4->has_codepoint('Q')); // 0 in glyphIdArray
    CHECK(c4->has_codepoint('R'));
    CHECK_FALSE(c4->has_codepoint('Z'));

    // Synthetic cmap Format 12: BMP + supplementary non-BMP codepoint U+1F600
    std::vector<uint8_t> fmt12;
    push_u16_be(fmt12, 12); // format
    push_u16_be(fmt12, 0);  // reserved
    push_u32_be(fmt12, 16 + 2 * 12);
    push_u32_be(fmt12, 0);  // language
    push_u32_be(fmt12, 2);  // numGroups
    push_u32_be(fmt12, 0x0041);
    push_u32_be(fmt12, 0x0045);
    push_u32_be(fmt12, 0); // startGlyphID 0 -> excludes 0x41, includes 0x42..0x45
    push_u32_be(fmt12, 0x1F600);
    push_u32_be(fmt12, 0x1F602);
    push_u32_be(fmt12, 50);

    std::vector<uint8_t> cmap12;
    push_u16_be(cmap12, 0);  // version
    push_u16_be(cmap12, 1);  // numTables
    push_u16_be(cmap12, 3);  // platformID (Windows)
    push_u16_be(cmap12, 10); // encodingID (Unicode full repertoire)
    push_u32_be(cmap12, 12);
    cmap12.insert(cmap12.end(), fmt12.begin(), fmt12.end());

    const auto sfnt_c12 = build_synthetic_sfnt({{0x636D6170u, cmap12}});
    auto c12 = read_sfnt_cmap_from_bytes(sfnt_c12);
    REQUIRE(c12.has_value());
    CHECK_FALSE(c12->has_codepoint(0x0041));
    CHECK(c12->has_codepoint(0x0042));
    CHECK(c12->has_codepoint(0x0045));
    CHECK(c12->has_codepoint(0x1F600));
    CHECK(c12->has_codepoint(0x1F602));
    CHECK_FALSE(c12->has_codepoint(0x1F603));

    // Truncated/corrupt buffers fail safely without UB or ASan errors.
    for (size_t n = 0; n < sfnt_c12.size(); n += 7) {
        std::span<const uint8_t> trunc(sfnt_c12.data(), n);
        (void)read_sfnt_cmap_from_bytes(trunc);
        (void)read_sfnt_vertical_metrics_from_bytes(trunc);
    }
    for (size_t n = 0; n < sfnt_c4.size(); n += 5) {
        std::span<const uint8_t> trunc(sfnt_c4.data(), n);
        (void)read_sfnt_cmap_from_bytes(trunc);
    }
}
