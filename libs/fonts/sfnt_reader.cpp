#include "fonts/sfnt_reader.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <vector>

namespace codelustrator::fonts {

namespace {

bool read_u16_be(const std::vector<uint8_t>& data, size_t offset, uint16_t& out) noexcept {
    if (offset + 2 > data.size()) return false;
    out = static_cast<uint16_t>((static_cast<uint16_t>(data[offset]) << 8) |
                                static_cast<uint16_t>(data[offset + 1]));
    return true;
}

bool read_u32_be(const std::vector<uint8_t>& data, size_t offset, uint32_t& out) noexcept {
    if (offset + 4 > data.size()) return false;
    out = (static_cast<uint32_t>(data[offset]) << 24) |
          (static_cast<uint32_t>(data[offset + 1]) << 16) |
          (static_cast<uint32_t>(data[offset + 2]) << 8) |
          static_cast<uint32_t>(data[offset + 3]);
    return true;
}

std::string decode_utf16be(const std::vector<uint8_t>& data, size_t offset, size_t length) {
    std::string out;
    if (offset + length > data.size()) return out;
    out.reserve(length / 2);
    for (size_t i = 0; i + 1 < length; i += 2) {
        const uint16_t cp =
            static_cast<uint16_t>((static_cast<uint16_t>(data[offset + i]) << 8) |
                                  static_cast<uint16_t>(data[offset + i + 1]));
        if (cp == 0) continue;
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::string decode_mac_roman(const std::vector<uint8_t>& data, size_t offset, size_t length) {
    std::string out;
    if (offset + length > data.size()) return out;
    out.reserve(length);
    for (size_t i = 0; i < length; ++i) {
        const uint8_t b = data[offset + i];
        if (b >= 0x20 && b < 0x7F) {
            out.push_back(static_cast<char>(b));
        }
    }
    return out;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    auto lower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    std::string h(haystack.size(), '\0');
    std::string n(needle.size(), '\0');
    std::transform(haystack.begin(), haystack.end(), h.begin(), lower);
    std::transform(needle.begin(), needle.end(), n.begin(), lower);
    return h.find(n) != std::string::npos;
}

} // namespace

std::optional<FontMetadata> read_sfnt_metadata(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::in | std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        return std::nullopt;
    }
    const std::streamoff size = file.tellg();
    if (size < 12) {
        return std::nullopt;
    }
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char*>(data.data()), size)) {
        return std::nullopt;
    }
    file.close(); // Non-locking: close immediately after reading snapshot.

    uint32_t sfnt_version = 0;
    uint16_t num_tables = 0;
    if (!read_u32_be(data, 0, sfnt_version) || !read_u16_be(data, 4, num_tables)) {
        return std::nullopt;
    }

    // Valid SFNT tags: TrueType (0x00010000 / 'true') or OpenType CFF ('OTTO').
    constexpr uint32_t kTrueType = 0x00010000u;
    constexpr uint32_t kTrueTag = 0x74727565u;
    constexpr uint32_t kOttoTag = 0x4F54544Fu;
    if (sfnt_version != kTrueType && sfnt_version != kTrueTag && sfnt_version != kOttoTag) {
        return std::nullopt;
    }

    uint32_t name_off = 0, name_len = 0;
    uint32_t os2_off = 0, os2_len = 0;
    uint32_t head_off = 0, head_len = 0;

    for (uint16_t i = 0; i < num_tables; ++i) {
        const size_t rec = 12 + static_cast<size_t>(i) * 16;
        uint32_t tag = 0, off = 0, len = 0;
        if (!read_u32_be(data, rec, tag) || !read_u32_be(data, rec + 8, off) ||
            !read_u32_be(data, rec + 12, len)) {
            break;
        }
        if (static_cast<size_t>(off) + static_cast<size_t>(len) > data.size()) {
            continue;
        }
        if (tag == 0x6E616D65u) { // 'name'
            name_off = off;
            name_len = len;
        } else if (tag == 0x4F532F32u) { // 'OS/2'
            os2_off = off;
            os2_len = len;
        } else if (tag == 0x68656164u) { // 'head'
            head_off = off;
            head_len = len;
        }
    }

    if (name_off == 0 || name_len < 6) {
        return std::nullopt;
    }

    FontMetadata meta;
    uint16_t count = 0;
    uint16_t str_storage_off = 0;
    if (!read_u16_be(data, name_off + 2, count) ||
        !read_u16_be(data, name_off + 4, str_storage_off)) {
        return std::nullopt;
    }

    int best_fam_rank = -1;
    int best_sub_rank = -1;
    const size_t storage_base = static_cast<size_t>(name_off) + static_cast<size_t>(str_storage_off);

    for (uint16_t i = 0; i < count; ++i) {
        const size_t rec = static_cast<size_t>(name_off) + 6 + static_cast<size_t>(i) * 12;
        uint16_t plat = 0, enc = 0, lang = 0, nid = 0, slen = 0, soff = 0;
        if (!read_u16_be(data, rec, plat) || !read_u16_be(data, rec + 2, enc) ||
            !read_u16_be(data, rec + 4, lang) || !read_u16_be(data, rec + 6, nid) ||
            !read_u16_be(data, rec + 8, slen) || !read_u16_be(data, rec + 10, soff)) {
            break;
        }
        (void)enc;

        if (nid != 1 && nid != 2 && nid != 16 && nid != 17) {
            continue;
        }

        int plat_rank = -1;
        std::string decoded;
        if (plat == 3) {
            plat_rank = (lang == 0x0409) ? 3 : 2;
            decoded = decode_utf16be(data, storage_base + soff, slen);
        } else if (plat == 1 && lang == 0) {
            plat_rank = 1;
            decoded = decode_mac_roman(data, storage_base + soff, slen);
        }
        if (decoded.empty() || plat_rank < 0) {
            continue;
        }

        if (nid == 16 || nid == 1) {
            const int rank = plat_rank + (nid == 16 ? 10 : 0);
            if (rank > best_fam_rank) {
                best_fam_rank = rank;
                meta.family = std::move(decoded);
            }
        } else if (nid == 17 || nid == 2) {
            const int rank = plat_rank + (nid == 17 ? 10 : 0);
            if (rank > best_sub_rank) {
                best_sub_rank = rank;
                meta.subfamily = std::move(decoded);
            }
        }
    }

    if (meta.family.empty()) {
        return std::nullopt;
    }

    // Weight and italic from OS/2 table.
    if (os2_off > 0 && os2_len >= 6) {
        uint16_t weight = 400;
        if (read_u16_be(data, os2_off + 4, weight) && weight >= 100 && weight <= 1000) {
            meta.weight = weight;
        }
        if (os2_len >= 64) {
            uint16_t fs_selection = 0;
            if (read_u16_be(data, os2_off + 62, fs_selection)) {
                meta.italic = ((fs_selection & 0x0001u) != 0) || ((fs_selection & 0x0200u) != 0);
            }
        }
    }

    // Fallback italic from head.macStyle or subfamily string.
    if (!meta.italic && head_off > 0 && head_len >= 46) {
        uint16_t mac_style = 0;
        if (read_u16_be(data, head_off + 44, mac_style)) {
            meta.italic = (mac_style & 0x0002u) != 0;
        }
    }
    if (!meta.italic &&
        (contains_ci(meta.subfamily, "italic") || contains_ci(meta.subfamily, "oblique"))) {
        meta.italic = true;
    }

    return meta;
}

} // namespace codelustrator::fonts
