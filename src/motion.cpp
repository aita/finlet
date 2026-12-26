#include "finlet/motion.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "finlet/ui.hpp"

namespace finlet {

float ease(Ease how, float t) noexcept {
    if (!(t > 0.0f)) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    const float left = 1.0f - t;
    switch (how) {
    case Ease::linear: return t;
    case Ease::in: return t * t * t;
    case Ease::out: return 1.0f - left * left * left;
    case Ease::in_out: return t < 0.5f ? 4.0f * t * t * t : 1.0f - 4.0f * left * left * left;
    case Ease::overshoot: {
        // A tenth too far at most: 1 - (k + 1) u^3 + k u^2, with u what is left.
        constexpr float k = 1.7f;
        return 1.0f - left * left * ((k + 1.0f) * left - k);
    }
    case Ease::bounce: {
        // It falls for `fall` of the time; then each jump takes half as long, and is a quarter as high.
        constexpr float fall = 4.0f / 11.0f;
        if (t < fall) return t / fall * (t / fall);
        float from = fall, half = fall * 0.5f, high = 0.25f;
        while (t >= from + 2.0f * half && high > 0.02f) {
            from += 2.0f * half;
            half *= 0.5f;
            high *= 0.25f;
        }
        const float u = (t - from - half) / half;
        return 1.0f - std::max(high * (1.0f - u * u), 0.0f);
    }
    case Ease::spring:
        return 1.0f - std::exp(-7.0f * t) * std::cos(3.0f * 3.14159265f * t);
    }
    return t;
}

namespace {

basic::Vec2 where(const Control &c, Moving what) noexcept {
    switch (what) {
    case Moving::opacity: return {c.opacity(), 0.0f};
    case Moving::scale: return {c.scale(), 0.0f};
    case Moving::shift: return as<basic::Vec2>(c.shift());
    case Moving::position: return as<basic::Vec2>(c.position());
    case Moving::size: return as<basic::Vec2>(c.size());
    case Moving::min_size: return as<basic::Vec2>(c.min_size_asked());
    }
    return {};
}
void put(Control &c, Moving what, basic::Vec2 v) {
    // (An ease may go past the end, where some have no value.)
    const Vec2 length = vec2(std::max(v.x, 0.0f), std::max(v.y, 0.0f));
    switch (what) {
    case Moving::opacity: c.set_opacity(std::clamp(v.x, 0.0f, 1.0f)); break;
    case Moving::scale: c.set_scale(std::max(v.x, 1.0e-3f)); break;
    case Moving::shift: c.set_shift(vec2(v.x, v.y)); break;
    case Moving::position: c.set_position(vec2(v.x, v.y)); break;
    case Moving::size: c.set_size(length); break;
    case Moving::min_size: c.set_min_size(length); break;
    }
}

}  // namespace

std::uint64_t Ui::animate(Control &control, const Motion &motion, std::function<void(float)> step, std::function<void()> done) {
    Run r;
    r.id = ++last_timer_;
    r.control = control.id();
    r.motion = motion;
    r.step = std::move(step);
    r.done = std::move(done);
    runs_.push_back(std::move(r));
    animating_ = true;
    return last_timer_;
}
std::uint64_t Ui::animate(Control &control, Moving what, Vec2 to, const Motion &motion, std::function<void()> done) {
    // What moves already goes on from where it is.
    std::erase_if(runs_, [&](const Run &r) { return r.control == control.id() && r.what == what; });
    const ControlId id = control.id();
    const basic::Vec2 a = where(control, what), b = as<basic::Vec2>(to);
    const std::uint64_t run = animate(control, motion, [this, id, what, a, b](float t) {
        Control *c = tree_.get(id);
        if (c) put(*c, what, t == 1.0f ? b : basic::Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
    }, std::move(done));
    runs_.back().what = what;
    return run;
}
bool Ui::stop_animation(std::uint64_t animation) noexcept {
    return std::erase_if(runs_, [animation](const Run &r) { return r.id == animation; }) > 0;
}

void Ui::run_animations() {
    if (runs_.empty()) return;
    // (By id: one may start and stop others.)
    Vector<std::uint64_t> ids;
    for (const Run &r : runs_) ids.push_back(r.id);
    for (std::uint64_t id : ids) {
        const auto at = std::find_if(runs_.begin(), runs_.end(), [id](const Run &r) { return r.id == id; });
        if (at == runs_.end()) continue;
        if (!tree_.get(at->control)) {
            runs_.erase(at);
            continue;
        }
        const Motion &m = at->motion;
        if (!at->begin) at->begin = now_ + (motion_ ? std::max(m.delay, 0.0) : 0.0);
        const double round = !motion_ || !(m.seconds > 0.0) ? 1.0e18 : (now_ - *at->begin) / m.seconds;
        const bool over = m.times > 0 && round >= m.times;
        // One that never ends stands still when nothing may move.
        const bool still = m.times <= 0 && round >= 1.0e17;
        double t = 0.0;
        bool backwards = false;
        if (over) {
            t = 1.0;
            backwards = m.back && m.times % 2 == 0;
        } else if (round > 0.0 && !still) {
            const double whole = std::floor(round);
            t = round - whole;
            backwards = m.back && std::fmod(whole, 2.0) == 1.0;
        }
        const float value = ease(m.ease, static_cast<float>(backwards ? 1.0 - t : t));
        if (over) {
            const Run last = std::move(*at);
            runs_.erase(at);
            if (last.step) last.step(value);
            if (last.done) last.done();
        } else {
            if (!still) animate();
            if (const std::function<void(float)> step = at->step) step(value);
        }
    }
}

}  // namespace finlet
