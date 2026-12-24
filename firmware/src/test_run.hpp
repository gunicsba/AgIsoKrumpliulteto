#pragma once
// Test run (design notes 5.2): the planting controller follows a simulated distance.
// Pure logic, no hardware (tests/test_test_run.cpp).
#include "jam.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace krumpli {

class TestRun {
public:
    struct Params {
        float speed_kmh, spacing_m, pulses_per_cup;
        float kp_pos;         // 1/s
        float kp, ki;         // PWM % per speed error %, and the same per second; 100 % speed = REFERENCE_CUPS_S
        float max_lag_cups;
        float soft_start_s;   // from 0 to the target speed
    };
    enum class Message { Ready, Running, Limit, Stopped, Refused, TooFast, Aborted, Jam, Lag };
    static constexpr float REFERENCE_CUPS_S = 10.0f;
    static constexpr float MAX_PULSE_HZ = 2300.0f;   // the encoder input loses pulses from 2.5 kHz
    static constexpr float LAG_ALARM_S = 3.0f, LIMIT_PWM = 95.0f;

    void open() { *this = TestRun(); }

    /// Machine stopped, planter lifted, screen open. Losing it stops the motor.
    void allow(bool allowed) {
        if (!allowed && running_) stop(Message::Aborted);
        allowed_ = allowed;
    }
    void start_stop(const Params &p) {
        if (running_) {
            stop(Message::Stopped);
        } else if (!allowed_) {
            message_ = Message::Refused;
        } else if (target_cups_s(p) * p.pulses_per_cup > MAX_PULSE_HZ) {
            message_ = Message::TooFast;
        } else {
            *this = TestRun();
            allowed_ = running_ = true;
            message_ = Message::Running;
        }
    }

    static float target_cups_s(const Params &p) { return p.speed_kmh / 3.6f / p.spacing_m; }

    /// One control cycle; returns the PWM in %.
    float update(float dt_s, std::uint32_t pulses, float actual_hz, const Params &p) {
        if (!running_) return 0.0f;
        if (target_cups_s(p) * p.pulses_per_cup > MAX_PULSE_HZ) {   // speed or spacing changed while running
            stop(Message::TooFast);
            return 0.0f;
        }
        const float ramp = p.soft_start_s > dt_s ? p.speed_kmh * dt_s / p.soft_start_s : p.speed_kmh;
        speed_kmh_ += std::clamp(p.speed_kmh - speed_kmh_, -ramp, ramp);
        const float v = speed_kmh_ / 3.6f;
        distance_m_ += v * dt_s;
        const float ff = v / p.spacing_m;   // cup/s

        error_cups_ += ff * dt_s - static_cast<float>(pulses) / p.pulses_per_cup;
        const bool lagging = error_cups_ >= p.max_lag_cups;
        error_cups_ = std::clamp(error_cups_, -p.max_lag_cups, p.max_lag_cups);   // the rest is dropped
        lag_s_ = lagging ? lag_s_ + dt_s : 0.0f;

        const float wanted = std::max(0.0f, ff + p.kp_pos * error_cups_);
        const float e = (wanted - actual_hz / p.pulses_per_cup) * 100.0f / REFERENCE_CUPS_S;
        const float integral = integral_ + p.ki * e * dt_s;
        const float raw = p.kp * e + integral;
        // anti-windup: at the limits the integral may only move back
        if ((raw < 100.0f || e < 0.0f) && (raw > 0.0f || e > 0.0f)) integral_ = std::clamp(integral, 0.0f, 100.0f);
        const float pwm = std::clamp(p.kp * e + integral_, 0.0f, 100.0f);
        pwm_avg_ += (pwm - pwm_avg_) * std::min(1.0f, dt_s / 1.0f);

        // slow planting with a coarse encoder: the pulses are far apart
        const float hz = ff * p.pulses_per_cup;
        if (jam_.step(dt_s, pwm > 0.0f, pulses, 1.0f + (hz > 0.0f ? 3.0f / hz : 0.0f))) {
            stop(Message::Jam);
            return 0.0f;
        }
        if (lag_s_ > LAG_ALARM_S) {
            stop(Message::Lag);
            return 0.0f;
        }
        run_s_ += dt_s;
        message_ = pwm_avg_ > LIMIT_PWM || lag_s_ > 0.5f ? Message::Limit : Message::Running;
        return pwm;
    }

    /// Rough estimate, 0 until it has settled.
    float max_speed_kmh() const {
        return running_ && run_s_ > 5.0f && pwm_avg_ > 1.0f ? speed_kmh_ * 100.0f / pwm_avg_ : 0.0f;
    }
    bool running() const { return running_; }
    float error_cups() const { return error_cups_; }
    float distance_m() const { return static_cast<float>(distance_m_); }
    Message message() const { return message_; }

private:
    void stop(Message m) {
        running_ = false;
        message_ = m;
    }

    bool allowed_ = false, running_ = false;
    Message message_ = Message::Ready;
    JamDetector jam_;
    double distance_m_ = 0.0;
    float speed_kmh_ = 0.0f, error_cups_ = 0.0f, integral_ = 0.0f, pwm_avg_ = 0.0f, lag_s_ = 0.0f, run_s_ = 0.0f;
};

} // namespace krumpli
