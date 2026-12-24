#pragma once
// ESP32S3 RCv1.7: MOT9 motor output, FLOW1 encoder, WORK1 work switch.
#include "pulse.hpp"

namespace board_io {

constexpr int CAN_TX = 17, CAN_RX = 16;

/// Motor pins low first, so call this before anything else.
bool init();
/// Forward PWM 0..100 %. IN2 = PWM, IN1 low: fits the onboard TB67H451 and an external Cytron (PWM + DIR) on H2 too.
void set_motor(float pct);
/// Encoder pulses since the last call.
krumpli::PulseSample take_encoder();
/// Raw contact, true = closed (the optocoupler pulls low).
bool work_contact();

} // namespace board_io
