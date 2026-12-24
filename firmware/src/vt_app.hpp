#pragma once
// The VT user interface: masks, keys, inputs and displayed values.
#include "calibration.hpp"
#include "motor_test.hpp"
#include "pulse.hpp"
#include "settings.hpp"
#include "test_run.hpp"

#include "isobus/isobus/can_internal_control_function.hpp"
#include "isobus/isobus/isobus_speed_distance_messages.hpp"
#include "isobus/isobus/isobus_virtual_terminal_client.hpp"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace krumpli {

class VtApp {
public:
    explicit VtApp(const Settings &settings) : settings_(settings) {}
    bool start(const std::uint8_t *pool, std::uint32_t size);

    /// One control cycle; returns the motor PWM in %.
    float update(std::uint32_t now_ms, float dt_s, const PulseSample &encoder, bool work_contact, bool ota_busy);

    /// True once, 2 s after the last change.
    bool take_settings_to_save(std::uint32_t now_ms);
    const Settings &settings() const { return settings_; }
    bool moving() const { return speed_kmh_ > 0.5f; }
    std::string status() const;

private:
    struct Event {
        enum class Type { Key, Value, Mask } type;
        std::uint16_t id;
        std::uint32_t value;   // key activation code, new value
        std::uint32_t time_ms;
    };
    void on_event(const Event &e);
    void on_key(std::uint16_t key);
    void show_mask(std::uint16_t mask);
    void show_alarm(std::uint16_t mask);
    void stop_motion();
    /// True while the terminal shows this working set, so STOP is within reach.
    bool on_screen() const;
    TestRun::Params test_params() const;
    void refresh_calibration();
    void refresh_test_run();
    void change_setting(std::uint16_t id, std::int32_t delta);
    void read_speed(std::uint32_t now_ms);
    void refresh(float pwm);
    void number(std::uint16_t id, std::uint32_t value);
    void text(std::uint16_t id, std::size_t length, const std::string &latin2);
    void fill(std::uint16_t id, std::uint8_t attribute, std::uint16_t fill_id);

    Settings settings_;
    bool dirty_ = false;
    std::uint32_t dirty_ms_ = 0;

    std::shared_ptr<isobus::InternalControlFunction> ecu_;
    std::shared_ptr<isobus::VirtualTerminalClient> vt_;
    std::unique_ptr<isobus::SpeedMessagesInterface> speed_;
    std::mutex events_lock_;
    std::vector<Event> events_;   // filled by the VT client thread, processed in update()

    bool connected_ = false;
    std::uint16_t mask_ = krumpli_pool::DM_MAIN;
    std::uint16_t alarm_return_ = krumpli_pool::DM_MAIN;   // where the alarm acknowledge goes back to
    MotorTest motor_;
    MotorTest jog_;   // only its key hold logic, for the calibration
    Calibration calibration_;
    TestRun test_run_;
    float calibration_pwm_ = 0.0f;
    PulseRate rate_{0.5f, 0.1f};
    PulseRate control_rate_{0.1f, 0.03f};   // less delay, for the controller
    std::uint32_t test_pulses_ = 0;
    bool work_down_ = false;
    int work_changed_ = 0;
    float speed_kmh_ = 0.0f, pwm_ = 0.0f;
    const char *speed_source_ = "NINCS";
    std::uint32_t refresh_ms_ = 0;
    int budget_ = 0;   // commands left in this refresh, so the bus is not flooded
    std::map<std::uint16_t, std::uint32_t> sent_numbers_;
    std::map<std::uint16_t, std::string> sent_texts_;
};

} // namespace krumpli
