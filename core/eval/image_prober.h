#pragma once

#include <filesystem>
#include <optional>

namespace codlustrator::eval {

struct ImageSize {
    double width = 0.0;
    double height = 0.0;
};

// Pure C++20 interface so core/eval/ never includes <thorvg.h>.
class IImageProber {
public:
    virtual ~IImageProber() = default;
    virtual std::optional<ImageSize> probe(const std::filesystem::path& path) const = 0;
};

// Built-in header prober supporting PNG (IHDR), JPEG (SOF0..SOF2), and SVG (width/height/viewBox).
class DefaultImageProber final : public IImageProber {
public:
    std::optional<ImageSize> probe(const std::filesystem::path& path) const override;
};

} // namespace codlustrator::eval
