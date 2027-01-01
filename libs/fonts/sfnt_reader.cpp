#include "fonts/sfnt_reader.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <vector>

namespace codlustrator::fonts {

namespace {

bool read_u16_be(std::span<const uint8_t> data, size_t offset, uint16_t& out) noexcept {
    if (offset > data.size() || data.size() - offset < 2) return false;
    out = static_cast<uint16_t>((static_cast<uint16_t>(data[offset]) << 8) |
                                static_cast<uint16_t>(data[offset + 1]));
    return true;
}

bool read_i16_be(std::span<const uint8_t> data, size_t offset, int16_t& out) noexcept {
    uint16_t raw = 0;
    if (!read_u16_be(data, offset, raw)) return false;
    out = static_cast<int16_t>(raw);
    return true;
}

bool read_u32_be(std::span<const uint8_t> data, size_t offset, uint32_t& out) noexcept {
    if (offset > data.size() || data.size() - offset < 4) return false;
    out = (static_cast<uint32_t>(data[offset]) << 24) |
          (static_cast<uint32_t>(data[offset + 1]) << 16) |
          (static_cast<uint32_t>(data[offset + 2]) << 8) |
          static_cast<uint32_t>(data[offset + 3]);
    return true;
}

std::optional<std::vector<uint8_t>> read_file_snapshot(const std::filesystem::path& path) {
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
    return data;
}

struct TableRange {
    size_t offset = 0;
    size_t length = 0;

    bool valid() const noexcept { return offset > 0 && length > 0; }
};

struct SfntDirectory {
    TableRange name;
    TableRange os2;
    TableRange head;
    TableRange hhea;
    TableRange cmap;
};

std::optional<SfntDirectory> parse_sfnt_directory(std::span<const uint8_t> data) noexcept {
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

    SfntDirectory dir;
    for (uint16_t i = 0; i < num_tables; ++i) {
        const size_t rec = 12 + static_cast<size_t>(i) * 16;
        uint32_t tag = 0, off = 0, len = 0;
        if (!read_u32_be(data, rec, tag) || !read_u32_be(data, rec + 8, off) ||
            !read_u32_be(data, rec + 12, len)) {
            break;
        }
        const size_t off_sz = static_cast<size_t>(off);
        const size_t len_sz = static_cast<size_t>(len);
        if (off_sz > data.size() || len_sz > data.size() - off_sz) {
            continue;
        }
        if (tag == 0x6E616D65u) { // 'name'
            dir.name = TableRange{off_sz, len_sz};
        } else if (tag == 0x4F532F32u) { // 'OS/2'
            dir.os2 = TableRange{off_sz, len_sz};
        } else if (tag == 0x68656164u) { // 'head'
            dir.head = TableRange{off_sz, len_sz};
        } else if (tag == 0x68686561u) { // 'hhea'
            dir.hhea = TableRange{off_sz, len_sz};
        } else if (tag == 0x636D6170u) { // 'cmap'
            dir.cmap = TableRange{off_sz, len_sz};
        }
    }
    return dir;
}

std::string decode_utf16be(std::span<const uint8_t> data, size_t offset, size_t length) {
    std::string out;
    if (offset > data.size() || length > data.size() - offset) return out;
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

std::string decode_mac_roman(std::span<const uint8_t> data, size_t offset, size_t length) {
    std::string out;
    if (offset > data.size() || length > data.size() - offset) return out;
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

void coalesce_ranges(std::vector<std::pair<uint32_t, uint32_t>>& ranges) {
    if (ranges.empty()) return;
    std::sort(ranges.begin(), ranges.end());
    size_t write = 0;
    for (size_t i = 1; i < ranges.size(); ++i) {
        const uint64_t end_plus_one = static_cast<uint64_t>(ranges[write].second) + 1ULL;
        if (static_cast<uint64_t>(ranges[i].first) <= end_plus_one) {
            if (ranges[i].second > ranges[write].second) {
                ranges[write].second = ranges[i].second;
            }
        } else {
            ++write;
            ranges[write] = ranges[i];
        }
    }
    ranges.resize(write + 1);
}

bool parse_cmap_format12(std::span<const uint8_t> data, size_t sub_off, size_t cmap_end,
                         SfntCmap& out) {
    if (sub_off > cmap_end || cmap_end - sub_off < 16) return false;
    uint32_t length = 0;
    uint32_t num_groups = 0;
    if (!read_u32_be(data, sub_off + 4, length) || !read_u32_be(data, sub_off + 12, num_groups)) {
        return false;
    }
    if (length < 16 || static_cast<size_t>(length) > cmap_end - sub_off) return false;
    if (16ULL + static_cast<uint64_t>(num_groups) * 12ULL > static_cast<uint64_t>(length)) {
        return false;
    }

    out.ranges.clear();
    out.ranges.reserve(num_groups);
    for (uint32_t i = 0; i < num_groups; ++i) {
        const size_t goff = sub_off + 16 + static_cast<size_t>(i) * 12;
        uint32_t start_char = 0;
        uint32_t end_char = 0;
        uint32_t start_glyph = 0;
        if (!read_u32_be(data, goff, start_char) || !read_u32_be(data, goff + 4, end_char) ||
            !read_u32_be(data, goff + 8, start_glyph)) {
            return false;
        }
        if (start_char > end_char) continue;
        if (start_glyph > 0) {
            out.ranges.emplace_back(start_char, end_char);
        } else if (start_char < end_char) {
            out.ranges.emplace_back(start_char + 1, end_char);
        }
    }
    coalesce_ranges(out.ranges);
    return true;
}

bool parse_cmap_format4(std::span<const uint8_t> data, size_t sub_off, size_t cmap_end,
                        SfntCmap& out) {
    if (sub_off > cmap_end || cmap_end - sub_off < 16) return false;
    uint16_t length = 0;
    uint16_t seg_count_x2 = 0;
    if (!read_u16_be(data, sub_off + 2, length) || !read_u16_be(data, sub_off + 6, seg_count_x2)) {
        return false;
    }
    if (length < 16 || static_cast<size_t>(length) > cmap_end - sub_off) return false;
    if (seg_count_x2 < 2 || (seg_count_x2 % 2) != 0) return false;
    const size_t min_size = 16 + 4 * static_cast<size_t>(seg_count_x2);
    if (min_size > static_cast<size_t>(length)) return false;

    const size_t sub_end = sub_off + static_cast<size_t>(length);
    const size_t seg_count = static_cast<size_t>(seg_count_x2) / 2;
    const size_t end_code_off = sub_off + 14;
    const size_t start_code_off = end_code_off + seg_count_x2 + 2;
    const size_t id_delta_off = start_code_off + seg_count_x2;
    const size_t id_range_offset_off = id_delta_off + seg_count_x2;

    out.ranges.clear();
    for (size_t i = 0; i < seg_count; ++i) {
        uint16_t end_code = 0;
        uint16_t start_code = 0;
        int16_t id_delta = 0;
        uint16_t id_range_offset = 0;
        if (!read_u16_be(data, end_code_off + i * 2, end_code) ||
            !read_u16_be(data, start_code_off + i * 2, start_code) ||
            !read_i16_be(data, id_delta_off + i * 2, id_delta) ||
            !read_u16_be(data, id_range_offset_off + i * 2, id_range_offset)) {
            return false;
        }
        if (start_code == 0xFFFFu && end_code == 0xFFFFu) break;
        if (start_code > end_code) continue;

        if (id_range_offset == 0) {
            const uint32_t zero_cp = (0x10000u - static_cast<uint32_t>(static_cast<uint16_t>(id_delta))) & 0xFFFFu;
            if (zero_cp >= start_code && zero_cp <= end_code) {
                if (zero_cp > start_code) {
                    out.ranges.emplace_back(start_code, zero_cp - 1);
                }
                if (zero_cp < end_code) {
                    out.ranges.emplace_back(zero_cp + 1, end_code);
                }
            } else {
                out.ranges.emplace_back(start_code, end_code);
            }
        } else {
            bool in_run = false;
            uint32_t run_start = 0;
            const size_t ro_slot = id_range_offset_off + i * 2;
            for (uint32_t cp = start_code; cp <= end_code; ++cp) {
                const size_t glyph_rel = static_cast<size_t>(id_range_offset) +
                                         static_cast<size_t>(cp - start_code) * 2;
                if (ro_slot > sub_end || glyph_rel > sub_end - ro_slot) {
                    if (in_run) {
                        out.ranges.emplace_back(run_start, cp - 1);
                        in_run = false;
                    }
                    break;
                }
                const size_t glyph_off = ro_slot + glyph_rel;
                if (glyph_off > sub_end || sub_end - glyph_off < 2) {
                    if (in_run) {
                        out.ranges.emplace_back(run_start, cp - 1);
                        in_run = false;
                    }
                    break;
                }
                uint16_t raw = 0;
                if (!read_u16_be(data, glyph_off, raw)) break;
                const uint32_t mapped =
                    (raw != 0) ? ((static_cast<uint32_t>(raw) +
                                   static_cast<uint32_t>(static_cast<uint16_t>(id_delta))) &
                                  0xFFFFu)
                               : 0u;
                if (mapped != 0) {
                    if (!in_run) {
                        run_start = cp;
                        in_run = true;
                    }
                } else if (in_run) {
                    out.ranges.emplace_back(run_start, cp - 1);
                    in_run = false;
                }
            }
            if (in_run) {
                out.ranges.emplace_back(run_start, end_code);
            }
        }
    }
    coalesce_ranges(out.ranges);
    return true;
}

} // namespace

bool SfntCmap::has_codepoint(uint32_t cp) const noexcept {
    if (ranges.empty()) return false;
    auto it = std::upper_bound(
        ranges.begin(), ranges.end(), cp,
        [](uint32_t val, const std::pair<uint32_t, uint32_t>& r) { return val < r.first; });
    if (it == ranges.begin()) return false;
    --it;
    return cp >= it->first && cp <= it->second;
}

std::optional<FontMetadata> read_sfnt_metadata(const std::filesystem::path& path) {
    auto bytes = read_file_snapshot(path);
    if (!bytes) return std::nullopt;
    std::span<const uint8_t> data(*bytes);

    auto dir = parse_sfnt_directory(data);
    if (!dir || !dir->name.valid() || dir->name.length < 6) {
        return std::nullopt;
    }

    FontMetadata meta;
    uint16_t count = 0;
    uint16_t str_storage_off = 0;
    if (!read_u16_be(data, dir->name.offset + 2, count) ||
        !read_u16_be(data, dir->name.offset + 4, str_storage_off)) {
        return std::nullopt;
    }

    int best_fam_rank = -1;
    int best_sub_rank = -1;
    const size_t storage_base = dir->name.offset + static_cast<size_t>(str_storage_off);
    if (storage_base > data.size()) {
        return std::nullopt;
    }

    for (uint16_t i = 0; i < count; ++i) {
        const size_t rec = dir->name.offset + 6 + static_cast<size_t>(i) * 12;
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
        if (static_cast<size_t>(soff) > data.size() - storage_base) {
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
    if (dir->os2.valid() && dir->os2.length >= 6) {
        uint16_t weight = 400;
        if (read_u16_be(data, dir->os2.offset + 4, weight) && weight >= 100 && weight <= 1000) {
            meta.weight = weight;
        }
        if (dir->os2.length >= 64) {
            uint16_t fs_selection = 0;
            if (read_u16_be(data, dir->os2.offset + 62, fs_selection)) {
                meta.italic = ((fs_selection & 0x0001u) != 0) || ((fs_selection & 0x0200u) != 0);
            }
        }
    }

    // Fallback italic from head.macStyle or subfamily string.
    if (!meta.italic && dir->head.valid() && dir->head.length >= 46) {
        uint16_t mac_style = 0;
        if (read_u16_be(data, dir->head.offset + 44, mac_style)) {
            meta.italic = (mac_style & 0x0002u) != 0;
        }
    }
    if (!meta.italic &&
        (contains_ci(meta.subfamily, "italic") || contains_ci(meta.subfamily, "oblique"))) {
        meta.italic = true;
    }

    return meta;
}

std::optional<SfntVerticalMetrics>
read_sfnt_vertical_metrics_from_bytes(std::span<const uint8_t> data) {
    auto dir = parse_sfnt_directory(data);
    if (!dir || !dir->head.valid() || dir->head.length < 20 || !dir->hhea.valid() ||
        dir->hhea.length < 10) {
        return std::nullopt;
    }

    SfntVerticalMetrics out;
    if (!read_u16_be(data, dir->head.offset + 18, out.units_per_em) || out.units_per_em == 0) {
        return std::nullopt;
    }
    if (!read_i16_be(data, dir->hhea.offset + 4, out.hhea_ascent) ||
        !read_i16_be(data, dir->hhea.offset + 6, out.hhea_descent) ||
        !read_i16_be(data, dir->hhea.offset + 8, out.hhea_linegap)) {
        return std::nullopt;
    }

    if (dir->os2.valid() && dir->os2.length >= 90) {
        uint16_t os2_version = 0;
        int16_t s_cap_height = 0;
        if (read_u16_be(data, dir->os2.offset, os2_version) &&
            read_i16_be(data, dir->os2.offset + 88, s_cap_height) && os2_version >= 2 &&
            s_cap_height > 0) {
            out.cap_height = static_cast<double>(s_cap_height);
            out.has_os2_cap_height = true;
            return out;
        }
    }

    out.cap_height = static_cast<double>(out.hhea_ascent) * 0.72;
    out.has_os2_cap_height = false;
    return out;
}

std::optional<SfntVerticalMetrics> read_sfnt_vertical_metrics(const std::filesystem::path& path) {
    auto bytes = read_file_snapshot(path);
    if (!bytes) return std::nullopt;
    return read_sfnt_vertical_metrics_from_bytes(*bytes);
}

std::optional<SfntCmap> read_sfnt_cmap_from_bytes(std::span<const uint8_t> data) {
    auto dir = parse_sfnt_directory(data);
    if (!dir || !dir->cmap.valid() || dir->cmap.length < 4) {
        return std::nullopt;
    }

    const size_t cmap_off = dir->cmap.offset;
    const size_t cmap_end = cmap_off + dir->cmap.length;
    uint16_t num_tables = 0;
    if (!read_u16_be(data, cmap_off + 2, num_tables)) {
        return std::nullopt;
    }

    std::optional<size_t> best_fmt12_off;
    int best_fmt12_rank = -1;
    std::optional<size_t> best_fmt4_off;
    int best_fmt4_rank = -1;

    for (uint16_t i = 0; i < num_tables; ++i) {
        const size_t rec = cmap_off + 4 + static_cast<size_t>(i) * 8;
        if (rec > cmap_end || cmap_end - rec < 8) break;
        uint16_t plat = 0;
        uint16_t enc = 0;
        uint32_t sub_rel = 0;
        if (!read_u16_be(data, rec, plat) || !read_u16_be(data, rec + 2, enc) ||
            !read_u32_be(data, rec + 4, sub_rel)) {
            break;
        }
        if (static_cast<size_t>(sub_rel) > cmap_end - cmap_off) continue;
        const size_t sub_off = cmap_off + static_cast<size_t>(sub_rel);
        uint16_t format = 0;
        if (!read_u16_be(data, sub_off, format)) continue;

        if (format == 12) {
            int rank = -1;
            if (plat == 3 && enc == 10) rank = 2;
            else if (plat == 0 && (enc == 4 || enc == 6)) rank = 1;
            if (rank > best_fmt12_rank) {
                best_fmt12_rank = rank;
                best_fmt12_off = sub_off;
            }
        } else if (format == 4) {
            int rank = -1;
            if (plat == 3 && enc == 1) rank = 2;
            else if (plat == 0 && enc <= 3) rank = 1;
            if (rank > best_fmt4_rank) {
                best_fmt4_rank = rank;
                best_fmt4_off = sub_off;
            }
        }
    }

    SfntCmap out;
    if (best_fmt12_off.has_value() && parse_cmap_format12(data, *best_fmt12_off, cmap_end, out)) {
        return out;
    }
    if (best_fmt4_off.has_value() && parse_cmap_format4(data, *best_fmt4_off, cmap_end, out)) {
        return out;
    }
    return std::nullopt;
}

std::optional<SfntCmap> read_sfnt_cmap(const std::filesystem::path& path) {
    auto bytes = read_file_snapshot(path);
    if (!bytes) return std::nullopt;
    return read_sfnt_cmap_from_bytes(*bytes);
}

} // namespace codlustrator::fonts
