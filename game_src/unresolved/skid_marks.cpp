#include "game_src/unresolved/skid_marks.hpp"
#include <cmath>

namespace roadwars {
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e8483
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e8306
Result SkidMarkEmitter::configure(float scalar, float half_width) {
    if (!std::isfinite(scalar) || scalar <= 0 || !std::isfinite(half_width) || half_width <= 0)
        return Result::invalid_argument;
    interval_ = .125f / scalar;
    half_width_ = half_width;
    reset();
    return Result::ok;
}
void SkidMarkEmitter::reset() {
    for (auto& strip : strips_) {
        strip.samples.clear();
        strip.committed_count = 0;
        ++strip.revision;
    }
    strip_index_ = point_count_ = 0;
    timer_ = 0;
    enabled_ = false;
}
void SkidMarkEmitter::pair(std::size_t index, Vec3 center, Vec3 from, Vec3 to, float v,
                           std::uint32_t color) {
    auto& samples = strips_[strip_index_].samples;
    if (samples.size() <= index)
        samples.resize(index + 1);
    samples[index] = {center, from, to, v, color};
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e86f0
void SkidMarkEmitter::commit(Vec3 point, std::uint32_t color) {
    auto& strip = strips_[strip_index_];
    if (point_count_ > 14)
        point_count_ = 0;
    points_[point_count_] = point;
    if (point_count_ > 0) {
        const auto previous = points_[point_count_ - 1];
        pair(strip.committed_count, previous, previous, point,
             static_cast<float>(point_count_ - 1), color);
        ++strip.committed_count;
    }
    ++point_count_;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e8928
void SkidMarkEmitter::endpoint(Vec3 point, std::uint32_t color) {
    auto& strip = strips_[strip_index_];
    const auto previous = points_[point_count_ - 1];
    if (point_count_ == 1) {
        strip.committed_count = 0;
        pair(0, previous, previous, point, 0, color);
        strip.committed_count = 1;
    }
    pair(strip.committed_count, point, previous, point, static_cast<float>(point_count_), color);
    strip.samples.resize(strip.committed_count + 1);
    ++strip.revision;
}
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e849c
// Tire-smoke subcall is handled by TireParticleEmitter; this helper owns only strips.
Result SkidMarkEmitter::advance(float dt, const TireParticleSource& source) {
    if (!std::isfinite(dt) || dt < 0 || !std::isfinite(source.position.x) ||
        !std::isfinite(source.position.y) || !std::isfinite(source.position.z))
        return Result::invalid_argument;
    if (!source.skid_enabled) {
        if (enabled_) {
            enabled_ = false;
            strip_index_ = (strip_index_ + 1) % strips_.size();
        }
        return Result::ok;
    }
    if (!enabled_) {
        point_count_ = 0;
        strips_[strip_index_].committed_count = 0;
        strips_[strip_index_].samples.clear();
        commit(source.position, source.skid_color_argb);
        timer_ = 0;
        enabled_ = true;
    } else {
        timer_ += dt;
        if (timer_ >= interval_) {
            timer_ = 0;
            commit(source.position, source.skid_color_argb);
        }
    }
    endpoint(source.position, source.skid_color_argb);
    return Result::ok;
}
} // namespace roadwars
