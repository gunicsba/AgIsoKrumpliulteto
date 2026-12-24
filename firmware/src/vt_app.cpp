#include "vt_app.hpp"

#include "messages.hpp"

#include "isobus/isobus/can_NAME_filter.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/can_partnered_control_function.hpp"
#include "isobus/utility/system_timing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace krumpli {
using namespace krumpli_pool;
using VT = isobus::VirtualTerminalClient;

namespace {
constexpr std::uint8_t ELLIPSE_FILL = 7, RECTANGLE_FILL = 5;   // attribute ids, ISO 11783-6
constexpr std::int32_t SPEED_TIMEOUT_MS = 500;

// Values this version does not calculate yet: cleared, because the pool has sample numbers in them.
struct Fixed {
    std::uint16_t id;
    std::uint32_t value;
};
constexpr Fixed NOT_YET[] = {
    {OUT_ACTUAL_SPACING, 0}, {OUT_POSITION_ERROR_BAR, 50}, {OUT_POSITION_ERROR, 10000}, {OUT_AREA_DAY, 0},
    {OUT_AREA_TOTAL, 0}, {OUT_SEEDS_DAY, 0}, {OUT_SEEDS_TOTAL, 0}, {OUT_MOTOR_CURRENT, 0}, {OUT_MOTOR_RPM, 0},
    // the pulses per motor turn are not known, and the MOT9 current is not measured
    {OUT_TEST_RPM_TARGET, 0}, {OUT_TEST_RPM_ACTUAL, 0}, {OUT_TEST_CURRENT, 0},
};
} // namespace

bool VtApp::start(const std::uint8_t *pool, std::uint32_t size) {
    isobus::NAME name(0);
    name.set_arbitrary_address_capable(true);
    name.set_industry_group(2);   // agriculture
    name.set_device_class(4);     // planters / seeders
    name.set_function_code(static_cast<std::uint8_t>(isobus::NAME::Function::RateControl));
    name.set_identity_number(0x16B01);   // not the seeder's, so both can be on one bus
    name.set_manufacturer_code(0);       // experimental
    ecu_ = isobus::CANNetworkManager::CANNetwork.create_internal_control_function(name, 0);
    const std::vector<isobus::NAMEFilter> filter = {
        isobus::NAMEFilter(isobus::NAME::NAMEParameters::FunctionCode,
                           static_cast<std::uint8_t>(isobus::NAME::Function::VirtualTerminal))};
    auto partner = isobus::CANNetworkManager::CANNetwork.create_partnered_control_function(0, filter);
    if (!ecu_ || !partner) return false;

    vt_ = std::make_shared<VT>(partner, ecu_);
    vt_->set_object_pool(0, pool, size);   // no version label: always uploaded, never an old pool from the terminal
    vt_->set_object_pool_scaling(0, 480, 60);
    const auto queue = [this](Event::Type type, std::uint16_t id, std::uint32_t value) {
        std::lock_guard<std::mutex> g(events_lock_);
        events_.push_back({type, id, value, isobus::SystemTiming::get_timestamp_ms()});
    };
    vt_->get_vt_soft_key_event_dispatcher().add_listener(
        [queue](const VT::VTKeyEvent &e) { queue(Event::Type::Key, e.objectID, static_cast<std::uint32_t>(e.keyEvent)); });
    vt_->get_vt_change_numeric_value_event_dispatcher().add_listener(
        [queue](const VT::VTChangeNumericValueEvent &e) { queue(Event::Type::Value, e.objectID, e.value); });
    vt_->get_vt_change_active_mask_event_dispatcher().add_listener(
        [queue](const VT::VTChangeActiveMaskEvent &e) { queue(Event::Type::Mask, e.maskObjectID, 0); });
    vt_->initialize(true);

    speed_ = std::make_unique<isobus::SpeedMessagesInterface>(nullptr);   // listen only
    speed_->initialize();
    return true;
}

float VtApp::update(std::uint32_t now_ms, float dt_s, const PulseSample &encoder, bool work_contact, bool ota_busy) {
    const bool connected = vt_ && vt_->get_is_connected();
    std::vector<Event> events;
    {
        std::lock_guard<std::mutex> g(events_lock_);
        events.swap(events_);
    }
    if (connected != connected_) {   // the terminal starts with the main screen and the values of the pool
        connected_ = connected;
        mask_ = DM_MAIN;
        sent_numbers_.clear();
        sent_texts_.clear();
        events.clear();
        stop_motion();
    }
    motor_.allow(connected_ && mask_ == DM_MOTOR_TEST && !ota_busy);
    // these run without a held key: only with the screen visible, the machine stopped and the planter lifted
    const bool may_run = connected_ && !ota_busy && on_screen() && !moving() && !work_down_;
    calibration_.allow(may_run && mask_ == DM_CALIBRATION);
    jog_.allow(may_run && mask_ == DM_CALIBRATION);
    test_run_.allow(may_run && mask_ == DM_TEST_RUN);
    if (connected_)
        for (const Event &e : events) on_event(e);

    rate_.update(dt_s, encoder, 0.5f);
    control_rate_.update(dt_s, encoder, 0.5f);
    test_pulses_ += encoder.count;
    // work switch: closed contact = lowered, unless inverted; 60 ms debounce
    const bool down = work_contact != (settings_.get(IN_WORK_SWITCH_INVERT) != 0);
    work_changed_ = down != work_down_ ? work_changed_ + 1 : 0;
    if (work_changed_ >= 3) work_down_ = down;
    read_speed(now_ms);

    pwm_ = motor_.step(now_ms, dt_s * 1000.0f, settings_.get(IN_MOTOR_TEST_PWM) * 0.1f, settings_.get(IN_SOFT_START));
    jog_.step(now_ms, dt_s * 1000.0f, 0.0f, 0.0f);
    if (!jog_.running()) calibration_.jog_released();
    if (calibration_.update(dt_s, encoder.count, settings_.get(IN_CAL_CUPS), settings_.get(IN_PULSES_PER_CUP))) {
        const float ramp_s = settings_.get(IN_SOFT_START) * 0.001f;
        calibration_pwm_ = std::min(calibration_pwm_ + (ramp_s > dt_s ? 100.0f * dt_s / ramp_s : 100.0f),
                                    settings_.get(IN_MOTOR_TEST_PWM) * 0.1f);
        pwm_ = calibration_pwm_;
    } else {
        calibration_pwm_ = 0.0f;
    }
    const bool was_running = test_run_.running();
    const float test_pwm = test_run_.update(dt_s, encoder.count, control_rate_.hz(), test_params());
    if (test_run_.running()) pwm_ = test_pwm;
    if (calibration_.jammed()) show_alarm(AM_JAM);
    if (was_running && !test_run_.running()) {
        if (test_run_.message() == TestRun::Message::Jam) show_alarm(AM_JAM);
        if (test_run_.message() == TestRun::Message::Lag) show_alarm(AM_LAG);
    }
    if (connected_ && now_ms - refresh_ms_ >= 200) {
        refresh_ms_ = now_ms;
        budget_ = 12;
        refresh(pwm_);
    }
    return pwm_;
}

void VtApp::on_event(const Event &e) {
    switch (e.type) {
    case Event::Type::Key:
        if (e.id == KEY_MOTOR_RUN) {
            switch (static_cast<VT::KeyActivationCode>(e.value)) {
            case VT::KeyActivationCode::ButtonPressedOrLatched: motor_.pressed(e.time_ms); break;
            case VT::KeyActivationCode::ButtonStillHeld: motor_.held(e.time_ms); break;
            default: motor_.stop(); break;   // released or aborted
            }
        } else if (e.id == KEY_CAL_JOG) {
            switch (static_cast<VT::KeyActivationCode>(e.value)) {
            case VT::KeyActivationCode::ButtonPressedOrLatched:
                if (mask_ != DM_CALIBRATION) break;
                jog_.pressed(e.time_ms);
                calibration_.jog_pressed();
                break;
            case VT::KeyActivationCode::ButtonStillHeld: jog_.held(e.time_ms); break;
            default: jog_.stop(); break;
            }
        } else if (static_cast<VT::KeyActivationCode>(e.value) == VT::KeyActivationCode::ButtonPressedOrLatched) {
            on_key(e.id);
        }
        break;
    case Event::Type::Value:
        if (settings_.set(e.id, e.value)) {
            if (e.id == IN_CAL_CUPS) calibration_.cups_changed();
            sent_numbers_[e.id] = e.value;   // the terminal shows it already
            dirty_ = true;
            dirty_ms_ = e.time_ms;
        } else {
            sent_numbers_.erase(e.id);       // refused: show the valid value again
        }
        break;
    case Event::Type::Mask:
        // sent when a mask has an error; do not run the motor from a screen that may not be there
        stop_motion();
        break;
    }
}

void VtApp::on_key(std::uint16_t key) {
    const auto step = static_cast<std::int32_t>(settings_.get(IN_SPACING_STEP));
    switch (key) {
    case KEY_SETTINGS: show_mask(DM_SETTINGS); break;
    case KEY_SERVICE: show_mask(DM_SERVICE); break;
    case KEY_CALIBRATE:
        show_mask(DM_CALIBRATION);
        calibration_.open();
        break;
    case KEY_TEST_RUN:
        settings_.set(IN_TEST_SPACING, settings_.get(IN_TARGET_SPACING));
        show_mask(DM_TEST_RUN);
        test_run_.open();
        break;
    case KEY_CAL_START_STOP:   // on both screens
        if (mask_ == DM_CALIBRATION) calibration_.start_stop();
        if (mask_ == DM_TEST_RUN) test_run_.start_stop(test_params());
        break;
    case KEY_CAL_JOG_FINE:
        if (mask_ == DM_CALIBRATION) calibration_.fine(settings_.get(IN_PULSES_PER_CUP));
        break;
    case KEY_CAL_ZERO:
        if (mask_ == DM_CALIBRATION) calibration_.zero();
        break;
    case KEY_CAL_SAVE:
        if (mask_ == DM_CALIBRATION) {
            const std::uint32_t v = calibration_.save(settings_.get(IN_CAL_CUPS), settings_.get(IN_PULSES_PER_CUP));
            if (v != 0 && settings_.set(IN_PULSES_PER_CUP, v)) {
                dirty_ = true;
                dirty_ms_ = isobus::SystemTiming::get_timestamp_ms();
            }
        }
        break;
    case KEY_ALARM_ACK: show_mask(alarm_return_); break;
    case KEY_MOTOR_TEST:
        test_pulses_ = 0;
        show_mask(DM_MOTOR_TEST);
        break;
    case KEY_HOME:   // one level up
        show_mask(mask_ == DM_SETTINGS ? DM_MAIN : mask_ == DM_SERVICE ? DM_SETTINGS : DM_SERVICE);
        break;
    case KEY_SPACING_UP: change_setting(IN_TARGET_SPACING, step); break;
    case KEY_SPACING_DOWN: change_setting(IN_TARGET_SPACING, -step); break;
    case KEY_MOTOR_PWM_UP: change_setting(IN_MOTOR_TEST_PWM, 10); break;
    case KEY_MOTOR_PWM_DOWN: change_setting(IN_MOTOR_TEST_PWM, -10); break;
    case KEY_TEST_SPEED_UP: change_setting(IN_TEST_SPEED, 5); break;
    case KEY_TEST_SPEED_DOWN: change_setting(IN_TEST_SPEED, -5); break;
    default: break;   // the counters are not implemented yet
    }
}

void VtApp::show_mask(std::uint16_t mask) {
    stop_motion();
    if (vt_->send_change_active_mask(0, mask)) mask_ = mask;
}

void VtApp::show_alarm(std::uint16_t mask) {
    alarm_return_ = mask_;
    show_mask(mask);
}

void VtApp::stop_motion() {
    motor_.allow(false);
    jog_.allow(false);
    calibration_.allow(false);
    test_run_.allow(false);
}

bool VtApp::on_screen() const { return vt_->get_active_working_set_master_address() == ecu_->get_address(); }

TestRun::Params VtApp::test_params() const {
    const auto get = [this](std::uint16_t id, float scale) { return settings_.get(id) * scale; };
    return {get(IN_TEST_SPEED, 0.1f), get(IN_TEST_SPACING, 0.001f), get(IN_PULSES_PER_CUP, 0.01f), get(IN_KP_POS, 0.01f),
            get(IN_PI_KP, 0.01f), get(IN_PI_KI, 0.01f), get(IN_MAX_LAG, 0.1f), get(IN_SOFT_START, 0.001f)};
}

void VtApp::change_setting(std::uint16_t id, std::int32_t delta) {
    for (const SettingDef &def : SETTINGS) {
        if (def.id != id) continue;
        const auto v = std::clamp<std::int64_t>(static_cast<std::int64_t>(settings_.get(id)) + delta, def.minimum, def.maximum);
        settings_.set(id, static_cast<std::uint32_t>(v));
        dirty_ = true;
        dirty_ms_ = isobus::SystemTiming::get_timestamp_ms();
    }
}

bool VtApp::take_settings_to_save(std::uint32_t now_ms) {
    if (!dirty_ || pwm_ > 0.0f || static_cast<std::int32_t>(now_ms - dirty_ms_) < 2000) return false;
    dirty_ = false;
    return true;
}

void VtApp::read_speed(std::uint32_t now_ms) {
    speed_kmh_ = 0.0f;
    speed_source_ = "NINCS";
    if (!speed_) return;
    speed_->update();
    const auto use = [&](const auto &m, const char *source) {
        if (!m || static_cast<std::int32_t>(now_ms - m->get_timestamp_ms()) > SPEED_TIMEOUT_MS) return false;
        const float kmh = m->get_machine_speed() * 0.0036f;   // mm/s
        if (kmh > 100.0f) return false;                       // error / not available
        speed_kmh_ = kmh;
        speed_source_ = source;
        return true;
    };
    if (speed_->get_number_received_machine_selected_speed_sources() > 0 && use(speed_->get_received_machine_selected_speed(0), "MSS")) return;
    if (speed_->get_number_received_ground_based_speed_sources() > 0 && use(speed_->get_received_ground_based_speed(0), "GROUND")) return;
    if (speed_->get_number_received_wheel_based_speed_sources() > 0) use(speed_->get_received_wheel_based_speed(0), "WHEEL");
}

void VtApp::refresh_calibration() {
    const std::uint32_t old_value = settings_.get(IN_PULSES_PER_CUP), pulses = calibration_.pulses();
    const std::uint32_t new_value = calibration_.value(settings_.get(IN_CAL_CUPS));
    text(OUT_CAL_MESSAGE, 40, centered(latin2(message_text(calibration_.message())), 40));
    const auto step = static_cast<int>(calibration_.step());
    const std::uint16_t circles[] = {OBJ_CAL_STEP1, OBJ_CAL_STEP2, OBJ_CAL_STEP3};
    for (int i = 0; i < 3; ++i) fill(circles[i], ELLIPSE_FILL, i < step ? FILL_GREEN : i == step ? FILL_ORANGE : FILL_GREY);
    number(OUT_CAL_PULSES, pulses);
    number(OUT_CAL_CUPS_DONE, static_cast<std::uint32_t>(std::lround(pulses * 1000.0 / old_value)));
    number(OUT_CAL_NEW, new_value);
    const double deviation = new_value == 0 ? 0.0 : (static_cast<double>(new_value) / old_value - 1.0) * 10000.0;
    number(OUT_CAL_DEVIATION, static_cast<std::uint32_t>(std::lround(100000.0 + std::min(deviation, 1e8))));
}

void VtApp::refresh_test_run() {
    const TestRun::Params p = test_params();
    text(OUT_TEST_MESSAGE, 40, centered(latin2(message_text(test_run_.message())), 40));
    number(OUT_TEST_CUPS_TARGET, static_cast<std::uint32_t>(std::lround(TestRun::target_cups_s(p) * 100.0f)));
    number(OUT_TEST_CUPS_ACTUAL, static_cast<std::uint32_t>(std::lround(rate_.hz() / p.pulses_per_cup * 100.0f)));
    number(OUT_TEST_POSITION_ERROR, static_cast<std::uint32_t>(std::lround(10000.0f + test_run_.error_cups() * 100.0f)));
    number(OUT_TEST_DISTANCE, static_cast<std::uint32_t>(std::lround(test_run_.distance_m() * 10.0f)));
    number(OUT_TEST_MAX_SPEED, static_cast<std::uint32_t>(std::lround(test_run_.max_speed_kmh() * 10.0f)));
}

void VtApp::refresh(float pwm) {
    // the open screen first, so a full budget never delays it
    if (mask_ == DM_CALIBRATION) refresh_calibration();
    if (mask_ == DM_TEST_RUN) refresh_test_run();
    const bool on = motor_.running();
    number(VAR_MOTOR_PWM, static_cast<std::uint32_t>(std::lround(pwm * 100.0f)));
    text(OUT_MOTOR_TEST_STATE, 8, on ? "FOROG" : "\xC1LL");
    fill(OBJ_MOTOR_TEST_LED, ELLIPSE_FILL, on ? FILL_GREEN : FILL_GREY);
    number(OUT_MOTOR_TEST_HZ, static_cast<std::uint32_t>(std::lround(rate_.hz())));
    number(OUT_MOTOR_TEST_PULSES, test_pulses_);
    number(OUT_MOTOR_TEST_CUPS, static_cast<std::uint32_t>(std::lround(rate_.hz() * 10000.0f / settings_.get(IN_PULSES_PER_CUP))));

    for (const SettingDef &def : SETTINGS) number(def.id, settings_.get(def.id));
    number(OUT_CAL_OLD, settings_.get(IN_PULSES_PER_CUP));
    // plants / ha = 10000 m2 / (row spacing cm * spacing mm)
    number(OUT_SEEDS_PER_HA, static_cast<std::uint32_t>(
                                 std::lround(1e9f / (settings_.get(IN_ROW_SPACING) * settings_.get(IN_TARGET_SPACING)))));
    number(OUT_SPEED, static_cast<std::uint32_t>(std::lround(speed_kmh_ * 100.0f)));
    text(OUT_SPEED_SOURCE, 6, speed_source_);
    text(OUT_WORK_SWITCH_TEXT, 5, work_down_ ? "LENT" : "FENT");
    fill(OBJ_WORK_SWITCH_LED, ELLIPSE_FILL, work_down_ ? FILL_GREEN : FILL_GREY);
    text(OUT_STATUS_TEXT, 9, "  TESZT");
    fill(OBJ_STATUS_BOX, RECTANGLE_FILL, FILL_ORANGE);
    text(OUT_MOTOR_STATE, 8, pwm > 0.0f ? "FOROG" : "\xC1LL");
    if (mask_ != DM_CALIBRATION) refresh_calibration();
    if (mask_ != DM_TEST_RUN) refresh_test_run();
    for (const Fixed &f : NOT_YET) number(f.id, f.value);
}

void VtApp::number(std::uint16_t id, std::uint32_t value) {
    const auto it = sent_numbers_.find(id);
    if ((it != sent_numbers_.end() && it->second == value) || budget_ <= 0) return;
    --budget_;
    if (vt_->send_change_numeric_value(id, value)) sent_numbers_[id] = value;
}

void VtApp::text(std::uint16_t id, std::size_t length, const std::string &latin2) {
    std::string s(latin2);
    s.resize(length, ' ');
    const auto it = sent_texts_.find(id);
    if ((it != sent_texts_.end() && it->second == s) || budget_ <= 0) return;
    --budget_;
    if (vt_->send_change_string_value(id, s)) sent_texts_[id] = s;
}

void VtApp::fill(std::uint16_t id, std::uint8_t attribute, std::uint16_t fill_id) {
    const auto it = sent_numbers_.find(id);
    if ((it != sent_numbers_.end() && it->second == fill_id) || budget_ <= 0) return;
    --budget_;
    if (vt_->send_change_attribute(id, attribute, static_cast<std::uint32_t>(fill_id))) sent_numbers_[id] = fill_id;
}

std::string VtApp::status() const {
    char s[256];
    std::snprintf(s, sizeof(s),
                  "Verzió: %s\nTerminál: %s\nMotor: %s, PWM %.1f %%\nJeladó: %.0f imp/s, %lu imp\n"
                  "Munkakapcsoló: %s\nSebesség: %.1f km/h (%s)",
                  KRUMPLI_FW_VERSION, connected_ ? "csatlakozva" : "nincs", pwm_ > 0.0f ? "forog" : "áll", pwm_,
                  rate_.hz(), static_cast<unsigned long>(test_pulses_), work_down_ ? "lent" : "fent", speed_kmh_, speed_source_);
    return s;
}

} // namespace krumpli
