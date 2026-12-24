#pragma once
// Motor test: fixed PWM while the RUN key is held. Pure logic, no hardware (tests/test_motor_test.cpp).
#include <cstdint>

namespace krumpli {

class MotorTest {
public:
    static constexpr std::uint32_t HOLD_TIMEOUT_MS = 500;   // the VT repeats "held" every 200 ms

    /// Only a fresh press starts the motor; a late "held" after a stop does not restart it.
    void pressed(std::uint32_t now_ms) {
        if (!allowed_) return;
        running_ = true;
        last_ms_ = now_ms;
    }
    void held(std::uint32_t now_ms) {
        if (running_ && !expired(now_ms)) last_ms_ = now_ms;
    }
    void stop() {
        running_ = false;
        out_pct_ = 0.0f;
    }
    /// Screen open, VT connected and no update running. Losing it stops the motor.
    void allow(bool allowed) {
        allowed_ = allowed;
        if (!allowed) stop();
    }
    /// One control cycle. ramp_ms: time from 0 to 100 %. Stopping is immediate.
    float step(std::uint32_t now_ms, float dt_ms, float pwm_pct, float ramp_ms) {
        if (running_ && expired(now_ms)) stop();
        if (!running_) return 0.0f;
        const float target = pwm_pct < 0.0f ? 0.0f : (pwm_pct > 100.0f ? 100.0f : pwm_pct);
        const float up = ramp_ms > dt_ms ? 100.0f * dt_ms / ramp_ms : 100.0f;
        out_pct_ = out_pct_ + up < target ? out_pct_ + up : target;
        return out_pct_;
    }
    bool running() const { return running_; }

private:
    /// Signed: a key event can be a little newer than the time taken at the start of the cycle.
    bool expired(std::uint32_t now_ms) const {
        return static_cast<std::int32_t>(now_ms - last_ms_) > static_cast<std::int32_t>(HOLD_TIMEOUT_MS);
    }

    bool allowed_ = false;
    bool running_ = false;
    std::uint32_t last_ms_ = 0;
    float out_pct_ = 0.0f;
};

} // namespace krumpli
