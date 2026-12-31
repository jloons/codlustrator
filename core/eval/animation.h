#pragma once

#include "ir/timeline.h"

namespace codelustrator::eval {

// Evaluates easing curve for normalized input u in [0, 1].
double evaluate_easing(const ir::EasingIR& ease, double u) noexcept;

// Wraps (if loop) or clamps raw_time_sec to [0, duration_sec].
double sample_timeline_time(double raw_time_sec, double duration_sec, bool loop) noexcept;

struct KeyframeSample {
    const ir::KeyframeIR* a = nullptr;
    const ir::KeyframeIR* b = nullptr;
    double eased_t = 0.0;
};

// Finds surrounding keyframes for sampled_time and computes eased interpolation factor in [0, 1].
KeyframeSample find_keyframe_sample(const ir::TrackIR& track, double sampled_time) noexcept;

} // namespace codelustrator::eval
