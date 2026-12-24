#pragma once
// Pulses per cup over N cups (design notes 5.1). Pure logic, no hardware (tests/test_calibration.cpp).
// Open loop: the motor turns at the PWM set on the motor test screen, forwards only.
#include "jam.hpp"

#include <cmath>
#include <cstdint>

namespace krumpli {

class Calibration {
public:
    enum class Step { Align, Turn, Finish };
    enum class Message { Align, Zeroed, Turning, Finish, Confirm, OutOfRange, Saved, NoPulses, Refused, Aborted };
    static constexpr float JAM_S = 2.0f, FINE_TIMEOUT_S = 1.0f;
    static constexpr std::uint32_t MIN_PPC = 100, MAX_PPC = 10000000;   // 0.01 pulse, as IN_PULSES_PER_CUP

    void open() { *this = Calibration(); }

    /// Machine stopped, planter lifted, screen open. Losing it stops the motor; the count is not valid any more.
    void allow(bool allowed) {
        if (!allowed && (step_ != Step::Align || motion_ != Motion::None)) {
            restart(Message::Aborted);
        }
        allowed_ = allowed;
    }

    void jog_pressed() { begin(Motion::Jog); }
    void jog_released() {
        if (motion_ == Motion::Jog) motion_ = Motion::None;
    }
    /// One small step: a twentieth of a cup by the old value.
    void fine(std::uint32_t old_ppc) {
        if (!begin(Motion::Fine)) return;
        const std::uint32_t n = old_ppc / 2000;
        fine_left_ = n > 0 ? n : 1;
        fine_s_ = 0.0f;
    }
    void zero() {
        if (motion_ != Motion::None) return;
        pulses_ = 0;
        auto_stopped_ = false;
        step_ = Step::Turn;
        message_ = Message::Zeroed;
    }
    void start_stop() {
        if (motion_ == Motion::Turn) {
            finish_turn();
        } else if (motion_ == Motion::None && step_ != Step::Align) {
            if (begin(Motion::Turn)) {
                step_ = Step::Turn;
                message_ = Message::Turning;
            }
        }
    }
    /// The new value to store in 0.01 pulse, or 0 if there is nothing to store (yet).
    std::uint32_t save(std::uint32_t cups, std::uint32_t old_ppc) {
        if (motion_ != Motion::None || step_ != Step::Finish) return 0;
        const std::uint32_t v = value(cups);
        if (v < MIN_PPC || v > MAX_PPC) {
            message_ = Message::OutOfRange;
            return 0;
        }
        // one miscounted cup is a difference of 1/N: ask once more from half of that
        const float deviation = std::fabs(static_cast<float>(v) / static_cast<float>(old_ppc) - 1.0f);
        if (deviation * static_cast<float>(cups) >= 0.5f && message_ != Message::Confirm) {
            message_ = Message::Confirm;
            return 0;
        }
        restart(Message::Saved);
        return v;
    }
    /// N changed on the screen: a pending confirmation was for another value.
    void cups_changed() {
        if (message_ == Message::Confirm) message_ = Message::Finish;
    }

    /// One control cycle; true = the motor has to turn. Pulses while coasting are counted too.
    bool update(float dt_s, std::uint32_t new_pulses, std::uint32_t cups, std::uint32_t old_ppc) {
        pulses_ += new_pulses;
        jammed_ = jam_.step(dt_s, motion_ != Motion::None, new_pulses, JAM_S);
        if (jammed_) {
            motion_ = Motion::None;
            jam_.reset();
            message_ = Message::NoPulses;
        }
        if (motion_ == Motion::Fine) {
            fine_s_ += dt_s;
            if (new_pulses >= fine_left_ || fine_s_ > FINE_TIMEOUT_S) {
                if (fine_s_ > FINE_TIMEOUT_S && new_pulses < fine_left_) message_ = Message::NoPulses;
                motion_ = Motion::None;
            } else {
                fine_left_ -= new_pulses;
            }
        }
        // half a cup before N by the old value; only once, so START can go on if the old value was wrong
        if (motion_ == Motion::Turn && !auto_stopped_ &&
            static_cast<double>(pulses_) * 100.0 >= (static_cast<double>(cups) - 0.5) * old_ppc) {
            auto_stopped_ = true;
            finish_turn();
        }
        return motion_ != Motion::None;
    }

    std::uint32_t value(std::uint32_t cups) const {
        if (step_ != Step::Finish || cups == 0) return 0;
        const double v = std::floor(static_cast<double>(pulses_) * 100.0 / cups + 0.5);
        return v > 4e9 ? 4000000000u : static_cast<std::uint32_t>(v);
    }
    bool running() const { return motion_ != Motion::None; }
    bool jammed() const { return jammed_; }   // in the last update
    std::uint32_t pulses() const { return pulses_; }
    Step step() const { return step_; }
    Message message() const { return message_; }

private:
    enum class Motion { None, Jog, Fine, Turn };

    bool begin(Motion m) {
        if (motion_ != Motion::None) return false;
        if (!allowed_) {
            message_ = Message::Refused;
            return false;
        }
        motion_ = m;
        jam_.reset();
        message_ = step_ == Step::Align ? Message::Align : step_ == Step::Turn ? Message::Zeroed : Message::Finish;
        return true;
    }
    void finish_turn() {
        motion_ = Motion::None;
        step_ = Step::Finish;
        message_ = Message::Finish;
    }
    void restart(Message m) {
        motion_ = Motion::None;
        step_ = Step::Align;
        message_ = m;
    }

    Motion motion_ = Motion::None;
    Step step_ = Step::Align;
    Message message_ = Message::Align;
    JamDetector jam_;
    bool allowed_ = false, jammed_ = false, auto_stopped_ = false;
    std::uint32_t pulses_ = 0, fine_left_ = 0;
    float fine_s_ = 0.0f;
};

} // namespace krumpli
