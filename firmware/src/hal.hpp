#pragma once
// What the planter needs from its board: board_io on the ESP32, the simulated machine on the PC.
#include "pulse.hpp"

namespace krumpli {

class Hal {
public:
    virtual ~Hal() = default;
    /// Forward PWM 0..100 %. Must not wait for anything, it is also called for the safe state.
    virtual void set_motor(float pct) = 0;
    /// Encoder pulses since the last call.
    virtual PulseSample take_encoder() = 0;
    /// Raw contact, true = closed.
    virtual bool work_contact() = 0;
    /// The motor must not turn now, e.g. during a firmware update.
    virtual bool motor_locked() { return false; }
};

} // namespace krumpli
