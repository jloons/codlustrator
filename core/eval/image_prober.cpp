#include "eval/image_prober.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace codlustrator::eval {

namespace {

uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint16_t read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) |
                                 static_cast<uint16_t>(p[1]));
}

std::optional<ImageSize> probe_png(const std::vector<uint8_t>& buf) noexcept {
    if (buf.size() < 24) return std::nullopt;
    static constexpr uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    for (size_t i = 0; i < 8; ++i) {
        if (buf[i] != kSig[i]) return std::nullopt;
    }
    if (buf[12] != 'I' || buf[13] != 'H' || buf[14] != 'D' || buf[15] != 'R') {
        return std::nullopt;
    }
    const uint32_t w = read_be32(buf.data() + 16);
    const uint32_t h = read_be32(buf.data() + 20);
    if (w == 0 || h == 0) return std::nullopt;
    return ImageSize{static_cast<double>(w), static_cast<double>(h)};
}

bool is_sof_marker(uint8_t m) noexcept {
    return (m >= 0xC0 && m <= 0xC3) || (m >= 0xC5 && m <= 0xC7) || (m >= 0xC9 && m <= 0xCB) ||
           (m >= 0xCD && m <= 0xCF);
}

std::optional<ImageSize> probe_jpeg(const std::vector<uint8_t>& buf) noexcept {
    if (buf.size() < 4 || buf[0] != 0xFF || buf[1] != 0xD8) return std::nullopt;
    size_t i = 2;
    while (i + 1 < buf.size()) {
        while (i < buf.size() && buf[i] != 0xFF) ++i;
        while (i < buf.size() && buf[i] == 0xFF) ++i;
        if (i >= buf.size()) break;
        const uint8_t marker = buf[i++];
        if (marker == 0xD9 || marker == 0xDA) break; // EOI or SOS
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) continue;
        if (i + 1 >= buf.size()) break;
        const uint16_t seg_len = read_be16(buf.data() + i);
        if (seg_len < 2 || i + seg_len > buf.size()) break;
        if (is_sof_marker(marker)) {
            if (seg_len < 7) return std::nullopt;
            const uint16_t h = read_be16(buf.data() + i + 3);
            const uint16_t w = read_be16(buf.data() + i + 5);
            if (w == 0 || h == 0) return std::nullopt;
            return ImageSize{static_cast<double>(w), static_cast<double>(h)};
        }
        i += seg_len;
    }
    return std::nullopt;
}

std::optional<double> parse_svg_number(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    if (sv.empty()) return std::nullopt;
    std::string tmp(sv);
    char* end = nullptr;
    const double val = std::strtod(tmp.c_str(), &end);
    if (end == tmp.c_str() || val <= 0.0) return std::nullopt;
    return val;
}

std::optional<std::string_view> find_xml_attr(std::string_view tag, std::string_view attr) {
    size_t pos = 0;
    while (pos < tag.size()) {
        size_t found = tag.find(attr, pos);
        if (found == std::string_view::npos) return std::nullopt;
        if (found > 0 && !std::isspace(static_cast<unsigned char>(tag[found - 1]))) {
            pos = found + attr.size();
            continue;
        }
        size_t i = found + attr.size();
        while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) ++i;
        if (i >= tag.size() || tag[i] != '=') {
            pos = i;
            continue;
        }
        ++i;
        while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) ++i;
        if (i >= tag.size() || (tag[i] != '"' && tag[i] != '\'')) {
            pos = i;
            continue;
        }
        const char quote = tag[i++];
        size_t end = tag.find(quote, i);
        if (end == std::string_view::npos) return std::nullopt;
        return tag.substr(i, end - i);
    }
    return std::nullopt;
}

std::optional<ImageSize> probe_svg(const std::vector<uint8_t>& buf) {
    std::string_view text(reinterpret_cast<const char*>(buf.data()), buf.size());
    const size_t svg_pos = text.find("<svg");
    if (svg_pos == std::string_view::npos) return std::nullopt;
    const size_t svg_end = text.find('>', svg_pos);
    if (svg_end == std::string_view::npos) return std::nullopt;
    const std::string_view tag = text.substr(svg_pos, svg_end - svg_pos + 1);

    std::optional<double> w;
    std::optional<double> h;
    if (auto wa = find_xml_attr(tag, "width")) {
        if (wa->find('%') == std::string_view::npos) w = parse_svg_number(*wa);
    }
    if (auto ha = find_xml_attr(tag, "height")) {
        if (ha->find('%') == std::string_view::npos) h = parse_svg_number(*ha);
    }
    if (w && h) return ImageSize{*w, *h};

    if (auto vb = find_xml_attr(tag, "viewBox")) {
        double nums[4] = {};
        int count = 0;
        std::string tmp(*vb);
        for (char& c : tmp) {
            if (c == ',') c = ' ';
        }
        const char* p = tmp.c_str();
        while (*p && count < 4) {
            while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
            if (!*p) break;
            char* end = nullptr;
            nums[count] = std::strtod(p, &end);
            if (end == p) break;
            ++count;
            p = end;
        }
        if (count == 4 && nums[2] > 0.0 && nums[3] > 0.0) {
            return ImageSize{w.value_or(nums[2]), h.value_or(nums[3])};
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<ImageSize> DefaultImageProber::probe(const std::filesystem::path& path) const {
    std::ifstream f(path, std::ios::in | std::ios::binary);
    if (!f.is_open()) return std::nullopt;

    // Read up to 64KB (more than enough for PNG IHDR, JPEG SOF markers, and SVG <svg> header).
    constexpr size_t kMaxProbeBytes = 65536;
    std::vector<uint8_t> buf(kMaxProbeBytes);
    f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    const auto nread = f.gcount();
    f.close();
    if (nread <= 0) return std::nullopt;
    buf.resize(static_cast<size_t>(nread));

    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".png") return probe_png(buf);
    if (ext == ".jpg" || ext == ".jpeg") return probe_jpeg(buf);
    if (ext == ".svg") return probe_svg(buf);
    return std::nullopt;
}

} // namespace codlustrator::eval
