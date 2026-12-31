#pragma once

#include "common/source_span.h"
#include "ir/prop.h"

#include <string>
#include <vector>

namespace codelustrator::ir {

enum class EaseKind {
    Linear,
    EaseIn,
    EaseOut,
    EaseInOut,
    Step,
    CubicBezier,
};

struct EasingIR {
    EaseKind kind = EaseKind::Linear;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 1.0;
    double y2 = 1.0;
};

struct KeyframeIR {
    double time_sec = 0.0;
    RawExpr value;
    EasingIR ease;
    SourceSpan span;
};

struct TrackIR {
    std::string target_node_id;
    std::string property_name;
    std::vector<KeyframeIR> keyframes;
    SourceSpan span;
};

struct TimelineIR {
    double duration_sec = 0.0;
    bool loop = false;
    std::vector<TrackIR> tracks;
    SourceSpan span;
};

} // namespace codelustrator::ir
