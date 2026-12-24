#pragma once
// The simulated machine: a motor with a dead band, the cup row with its encoder, and the work switch.
#include "pulse.hpp"

#include <algorithm>
#include <cstdint>

class Plant {
public:
    static constexpr float PULSES_PER_CUP = 130.4f;   // not the default 128, so the calibration has something to find
    bool lowered = false, jammed = false;

    krumpli::PulseSample step(float dt_s, float pwm) {
        const float goal = pwm > DEAD_BAND && !jammed ? FULL_CUPS_S * (pwm - DEAD_BAND) / (100.0f - DEAD_BAND) : 0.0f;
        speed_ += (goal - speed_) * std::min(1.0f, dt_s / (jammed ? 0.02f : 0.15f));
        cups_ += speed_ * dt_s;
        const auto total = static_cast<std::uint32_t>(cups_ * PULSES_PER_CUP);
        krumpli::PulseSample s;
        s.count = total - counted_;
        counted_ = total;
        since_s_ += dt_s;
        if (s.count > 0) {
            period_s_ = since_s_ / static_cast<float>(s.count);
            since_s_ = 0.0f;
        }
        s.last_period_us = static_cast<std::uint32_t>(std::min(period_s_, 1000.0f) * 1e6f);
        s.us_since_last = counted_ == 0 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(std::min(since_s_, 1000.0f) * 1e6f);
        return s;
    }
    double cups() const { return cups_; }

private:
    static constexpr float FULL_CUPS_S = 9.0f, DEAD_BAND = 12.0f;
    double cups_ = 0.0;
    float speed_ = 0.0f, since_s_ = 0.0f, period_s_ = 0.0f;
    std::uint32_t counted_ = 0;
};
