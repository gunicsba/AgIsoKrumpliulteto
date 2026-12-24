#pragma once
// WiFi access point (KRUMPLI-XXXX) with one page: http://192.168.4.1, status and firmware update.
#include <string>

namespace ota_web {
bool start();
/// True while an update is being written and until the restart after it: the motor must stay off.
bool busy();
/// The control loop reports here; an update is refused while the machine moves, and waits for the motor to stop.
void report(bool moving, bool motor_off, const std::string &status);
/// Marks the running firmware as good, otherwise the bootloader goes back to the previous one.
void confirm_running_firmware();
} // namespace ota_web
