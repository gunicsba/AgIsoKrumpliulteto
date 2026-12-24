#pragma once
// No encoder pulse although the motor is driven: jam, broken chain or encoder cable.
#include <cstdint>

namespace krumpli {

class JamDetector {
public:
    void reset() { silent_s_ = 0.0f; }
    /// True when no pulse came for limit_s of driving.
    bool step(float dt_s, bool driven, std::uint32_t pulses, float limit_s) {
        silent_s_ = driven && pulses == 0 ? silent_s_ + dt_s : 0.0f;
        return silent_s_ > limit_s;
    }

private:
    float silent_s_ = 0.0f;
};

} // namespace krumpli
