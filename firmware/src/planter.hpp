#pragma once
// The potato planter as an implement of AgIsoImplementBase: keys, screens, motor test, calibration, test run.
// The base does the address, diagnostics, VT connection, tractor speed and the safe state.
#include "calibration.hpp"
#include "hal.hpp"
#include "motor_test.hpp"
#include "pulse.hpp"
#include "screen.hpp"
#include "settings.hpp"
#include "test_run.hpp"

#include "agiso_implement/implement.hpp"

#include <string>
#include <vector>

namespace krumpli {

/// What is different on every unit.
struct Unit {
    std::uint32_t identity_number;   // 21 bits
    std::string serial_number;
    std::string hardware_id;
};

class Planter : public agiso::Implement {
public:
    /// The pool must live as long as the planter.
    Planter(Hal &hal, const Settings &settings, const Unit &unit, const std::uint8_t *pool, std::uint32_t pool_size)
        : hal_(hal), settings_(settings), unit_(unit), pool_(pool), pool_size_(pool_size) {}

    agiso::Identity identity() const override;
    agiso::Capabilities capabilities() const override;
    agiso::Geometry geometry() const override;
    std::vector<std::string> languages() const override { return {"hu"}; }
    agiso::ObjectPool object_pool(const std::string &language) const override;
    void on_start(agiso::ImplementRuntime &runtime) override;
    void enter_safe_state(agiso::SafeReason reason) override;
    bool read_work_switch() override;
    void on_vt_connected() override;
    void on_vt_event(const agiso::VtEvent &event) override;
    void tick(const agiso::Inputs &in) override;

    /// True once, 2 s after the last change.
    bool take_settings_to_save(std::uint32_t now_ms);
    const Settings &settings() const { return settings_; }
    bool moving() const { return speed_kmh_ > 0.5f; }
    std::string status() const;

private:
    void handle_event(const agiso::VtEvent &event);
    void on_key(std::uint16_t key);
    void on_value(std::uint16_t id, std::uint32_t value);
    void show_mask(std::uint16_t mask);
    void show_alarm(std::uint16_t mask);

    /// Something that turns the motor was started and has not finished.
    bool motion_active() const { return motor_.running() || jog_.running() || calibration_.running() || test_run_.running(); }
    void allow_motion(const agiso::Inputs &in);
    void stop_motion();
    float motor_pwm(float dt_s, const PulseSample &encoder);
    bool stop_button() const;

    TestRun::Params test_params() const;
    void change_setting(std::uint16_t id, std::int32_t delta);
    void setting_changed();

    void refresh();
    void refresh_calibration();
    void refresh_test_run();
    std::string message_line(const char *utf8) const;

    Hal &hal_;
    Settings settings_;
    const Unit unit_;
    const std::uint8_t *const pool_;
    const std::uint32_t pool_size_;
    agiso::ImplementRuntime *runtime_ = nullptr;

    bool dirty_ = false;
    std::uint32_t dirty_ms_ = 0;

    Screen screen_;
    bool connected_ = false;
    std::uint16_t mask_ = krumpli_pool::DM_MAIN;
    std::uint16_t alarm_return_ = krumpli_pool::DM_MAIN;   // where the alarm acknowledge goes back to
    float refresh_s_ = 0.0f;

    MotorTest motor_;
    MotorTest jog_;   // only its key hold logic, for the calibration
    Calibration calibration_;
    TestRun test_run_;
    float calibration_pwm_ = 0.0f;
    PulseRate rate_{0.5f, 0.1f};
    PulseRate control_rate_{0.1f, 0.03f};   // less delay, for the controller
    std::uint32_t test_pulses_ = 0;
    float pwm_ = 0.0f;

    bool work_down_ = false;
    int work_changed_ = 0;
    float speed_kmh_ = 0.0f;
    agiso::SpeedSource speed_source_ = agiso::SpeedSource::None;
};

} // namespace krumpli
