#include "planter.hpp"

#include "messages.hpp"

#include "agiso_implement/implement_runtime.hpp"
#include "isobus/utility/system_timing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace krumpli {
using namespace krumpli_pool;
using agiso::SafeReason;
using agiso::VtEvent;

namespace {
constexpr std::uint8_t ELLIPSE_FILL = 7, RECTANGLE_FILL = 5;   // attribute ids, ISO 11783-6
constexpr float REFRESH_S = 0.2f;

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

const char *speed_source_text(agiso::SpeedSource source) {   // 6 characters in the pool
    using S = agiso::SpeedSource;
    switch (source) {
    case S::None: return "NINCS";
    case S::MachineSelected: return "MSS";
    case S::Ground: return "GROUND";
    case S::Wheel: return "WHEEL";
    case S::Gps: return "GPS";
    case S::Own: return "GEP";
    case S::Simulated: return "SZIM.";
    }
    return "";
}
} // namespace

// --- What the planter is --------------------------------------------------------------------------

agiso::Identity Planter::identity() const {
    agiso::Identity id;
    id.manufacturerCode = 0;   // experimental, there is no code of our own
    id.identityNumber = unit_.identity_number;
    id.deviceClass = 4;        // planters / seeders
    id.functionCode = static_cast<std::uint8_t>(isobus::NAME::Function::RateControl);
    id.partNumber = "KRUMPLI-1";
    id.serialNumber = unit_.serial_number;
    id.manufacturerName = "AgIsoKrumpliulteto";
    id.hardwareId = unit_.hardware_id;
    id.softwareVersion = KRUMPLI_FW_VERSION;
    id.productCode = "KRUMPLI-1";
    id.productBrand = "AgIso";
    id.productModel = "Krumpliulteto";
    return id;
}

agiso::Capabilities Planter::capabilities() const {
    agiso::Capabilities can;
    can.virtualTerminal = true;
    // Everything that turns the motor now is for a standing machine, also on the bench without a tractor.
    // Planting has to stop by itself when there is no speed.
    can.safeStateWithoutTractorSpeed = false;
    return can;
}

agiso::Geometry Planter::geometry() const {
    agiso::Geometry g;   // the rows and their width come with the Task Controller
    g.workSwitch = true;
    return g;
}

agiso::ObjectPool Planter::object_pool(const std::string &) const { return {pool_, pool_size_, POOL_VERSION}; }

void Planter::on_start(agiso::ImplementRuntime &runtime) {
    runtime_ = &runtime;
    screen_.set_vt(runtime.get_vt());
}

// --- Control -------------------------------------------------------------------------------------

void Planter::enter_safe_state(SafeReason) {
    hal_.set_motor(0.0f);
    pwm_ = 0.0f;
    stop_motion();
}

bool Planter::read_work_switch() {
    // closed contact = lowered, unless inverted; 60 ms debounce
    const bool down = hal_.work_contact() != (settings_.get(IN_WORK_SWITCH_INVERT) != 0);
    work_changed_ = down != work_down_ ? work_changed_ + 1 : 0;
    if (work_changed_ >= 3) work_down_ = down;
    return work_down_;
}

void Planter::tick(const agiso::Inputs &in) {
    connected_ = in.vtConnected;
    speed_kmh_ = in.speed_kmh.value_or(0.0f);
    speed_source_ = in.speedSource;
    const PulseSample encoder = hal_.take_encoder();
    rate_.update(in.elapsed_s, encoder, 0.5f);
    control_rate_.update(in.elapsed_s, encoder, 0.5f);
    test_pulses_ += encoder.count;

    if (!in.service) {
        // a held key that the base counts as released is no reason to begin the calibration again
        motor_.stop();
        jog_.stop();
        calibration_.jog_released();
        if (motion_active()) stop_motion();
    }
    allow_motion(in);
    pwm_ = motor_pwm(in.elapsed_s, encoder);
    if (!in.service) pwm_ = 0.0f;
    hal_.set_motor(pwm_);
    // every motion needs its own key press
    if (!motion_active()) runtime_->end_service();

    refresh_s_ += in.elapsed_s;
    if (connected_ && refresh_s_ >= REFRESH_S) {
        refresh_s_ = 0.0f;
        screen_.begin_refresh();
        refresh();
    }
}

void Planter::allow_motion(const agiso::Inputs &in) {
    const bool possible = in.vtConnected && !hal_.motor_locked() && !stop_button() &&
                          !runtime_->get_reason_active(SafeReason::AddressLost);
    motor_.allow(possible && mask_ == DM_MOTOR_TEST);
    // these run without a held key: only with the screen visible, the machine stopped and the planter lifted
    const bool may_run = possible && in.screenShown && !moving() && !in.inWorkPosition;
    calibration_.allow(may_run && mask_ == DM_CALIBRATION);
    jog_.allow(may_run && mask_ == DM_CALIBRATION);
    test_run_.allow(may_run && mask_ == DM_TEST_RUN);
}

void Planter::stop_motion() {
    motor_.allow(false);
    jog_.allow(false);
    calibration_.allow(false);
    test_run_.allow(false);
}

float Planter::motor_pwm(float dt_s, const PulseSample &encoder) {
    const std::uint32_t now_ms = isobus::SystemTiming::get_timestamp_ms();
    float pwm = motor_.step(now_ms, dt_s * 1000.0f, settings_.get(IN_MOTOR_TEST_PWM) * 0.1f, settings_.get(IN_SOFT_START));
    jog_.step(now_ms, dt_s * 1000.0f, 0.0f, 0.0f);
    if (!jog_.running()) calibration_.jog_released();
    if (calibration_.update(dt_s, encoder.count, settings_.get(IN_CAL_CUPS), settings_.get(IN_PULSES_PER_CUP))) {
        const float ramp_s = settings_.get(IN_SOFT_START) * 0.001f;
        calibration_pwm_ = std::min(calibration_pwm_ + (ramp_s > dt_s ? 100.0f * dt_s / ramp_s : 100.0f),
                                    settings_.get(IN_MOTOR_TEST_PWM) * 0.1f);
        pwm = calibration_pwm_;
    } else {
        calibration_pwm_ = 0.0f;
    }
    const bool was_running = test_run_.running();
    const float test_pwm = test_run_.update(dt_s, encoder.count, control_rate_.hz(), test_params());
    if (test_run_.running()) pwm = test_pwm;
    if (calibration_.jammed()) show_alarm(AM_JAM);
    if (was_running && !test_run_.running()) {
        if (test_run_.message() == TestRun::Message::Jam) show_alarm(AM_JAM);
        if (test_run_.message() == TestRun::Message::Lag) show_alarm(AM_LAG);
    }
    return pwm;
}

bool Planter::stop_button() const { return runtime_ != nullptr && runtime_->get_reason_active(SafeReason::StopAll); }

// --- The operator --------------------------------------------------------------------------------

void Planter::on_vt_connected() {   // the terminal starts with the main screen and the values of the pool
    mask_ = DM_MAIN;
    screen_.reset();
    stop_motion();
}

void Planter::on_vt_event(const VtEvent &event) {
    const bool was_active = motion_active();
    handle_event(event);
    if (!motion_active()) {
        runtime_->end_service();
    } else if (!was_active) {
        const bool by_held_key = event.objectId == KEY_MOTOR_RUN || event.objectId == KEY_CAL_JOG;
        if (!runtime_->begin_service(by_held_key ? agiso::Service::WhileHeld : agiso::Service::WhileScreenShown)) stop_motion();
    }
}

void Planter::handle_event(const VtEvent &event) {
    if (event.type == VtEvent::Type::Number) {
        on_value(event.objectId, event.value);
        return;
    }
    if (event.type != VtEvent::Type::SoftKey) return;
    const std::uint32_t now_ms = isobus::SystemTiming::get_timestamp_ms();
    const bool pressed = event.action == VtEvent::Action::ButtonPressedOrLatched;
    const bool held = event.action == VtEvent::Action::ButtonStillHeld;   // otherwise released or aborted
    if (held && (event.objectId == KEY_MOTOR_RUN || event.objectId == KEY_CAL_JOG)) runtime_->hold_service();
    if (event.objectId == KEY_MOTOR_RUN) {
        if (pressed) motor_.pressed(now_ms);
        else if (held) motor_.held(now_ms);
        else motor_.stop();
    } else if (event.objectId == KEY_CAL_JOG) {
        if (pressed && mask_ == DM_CALIBRATION) {
            jog_.pressed(now_ms);
            calibration_.jog_pressed();
        } else if (held) {
            jog_.held(now_ms);
        } else if (!pressed) {
            jog_.stop();
        }
    } else if (pressed) {
        on_key(event.objectId);
    }
}

void Planter::on_value(std::uint16_t id, std::uint32_t value) {
    if (!settings_.set(id, value)) {
        screen_.forget(id);   // refused: show the valid value again
        return;
    }
    if (id == IN_CAL_CUPS) calibration_.cups_changed();
    screen_.typed_in(id, value);
    setting_changed();
}

void Planter::on_key(std::uint16_t key) {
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
            if (v != 0 && settings_.set(IN_PULSES_PER_CUP, v)) setting_changed();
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

void Planter::show_mask(std::uint16_t mask) {
    stop_motion();
    if (screen_.show_mask(mask)) mask_ = mask;
}

void Planter::show_alarm(std::uint16_t mask) {
    alarm_return_ = mask_;
    show_mask(mask);
}

// --- Settings ------------------------------------------------------------------------------------

TestRun::Params Planter::test_params() const {
    const auto get = [this](std::uint16_t id, float scale) { return settings_.get(id) * scale; };
    return {get(IN_TEST_SPEED, 0.1f), get(IN_TEST_SPACING, 0.001f), get(IN_PULSES_PER_CUP, 0.01f), get(IN_KP_POS, 0.01f),
            get(IN_PI_KP, 0.01f), get(IN_PI_KI, 0.01f), get(IN_MAX_LAG, 0.1f), get(IN_SOFT_START, 0.001f)};
}

void Planter::change_setting(std::uint16_t id, std::int32_t delta) {
    for (const SettingDef &def : SETTINGS) {
        if (def.id != id) continue;
        const auto v = std::clamp<std::int64_t>(static_cast<std::int64_t>(settings_.get(id)) + delta, def.minimum, def.maximum);
        settings_.set(id, static_cast<std::uint32_t>(v));
        setting_changed();
    }
}

void Planter::setting_changed() {
    dirty_ = true;
    dirty_ms_ = isobus::SystemTiming::get_timestamp_ms();
}

bool Planter::take_settings_to_save(std::uint32_t now_ms) {
    if (!dirty_ || pwm_ > 0.0f || static_cast<std::int32_t>(now_ms - dirty_ms_) < 2000) return false;
    dirty_ = false;
    return true;
}

// --- The screens ---------------------------------------------------------------------------------

std::string Planter::message_line(const char *utf8) const {
    return centered(latin2(stop_button() ? "Be van nyomva a közös STOP gomb!" : utf8), 40);
}

void Planter::refresh_calibration() {
    const std::uint32_t old_value = settings_.get(IN_PULSES_PER_CUP), pulses = calibration_.pulses();
    const std::uint32_t new_value = calibration_.value(settings_.get(IN_CAL_CUPS));
    screen_.text(OUT_CAL_MESSAGE, 40, message_line(message_text(calibration_.message())));
    const auto step = static_cast<int>(calibration_.step());
    const std::uint16_t circles[] = {OBJ_CAL_STEP1, OBJ_CAL_STEP2, OBJ_CAL_STEP3};
    for (int i = 0; i < 3; ++i) screen_.fill(circles[i], ELLIPSE_FILL, i < step ? FILL_GREEN : i == step ? FILL_ORANGE : FILL_GREY);
    screen_.number(OUT_CAL_PULSES, pulses);
    screen_.number(OUT_CAL_CUPS_DONE, static_cast<std::uint32_t>(std::lround(pulses * 1000.0 / old_value)));
    screen_.number(OUT_CAL_NEW, new_value);
    const double deviation = new_value == 0 ? 0.0 : (static_cast<double>(new_value) / old_value - 1.0) * 10000.0;
    screen_.number(OUT_CAL_DEVIATION, static_cast<std::uint32_t>(std::lround(100000.0 + std::min(deviation, 1e8))));
}

void Planter::refresh_test_run() {
    const TestRun::Params p = test_params();
    screen_.text(OUT_TEST_MESSAGE, 40, message_line(message_text(test_run_.message())));
    screen_.number(OUT_TEST_CUPS_TARGET, static_cast<std::uint32_t>(std::lround(TestRun::target_cups_s(p) * 100.0f)));
    screen_.number(OUT_TEST_CUPS_ACTUAL, static_cast<std::uint32_t>(std::lround(rate_.hz() / p.pulses_per_cup * 100.0f)));
    screen_.number(OUT_TEST_POSITION_ERROR, static_cast<std::uint32_t>(std::lround(10000.0f + test_run_.error_cups() * 100.0f)));
    screen_.number(OUT_TEST_DISTANCE, static_cast<std::uint32_t>(std::lround(test_run_.distance_m() * 10.0f)));
    screen_.number(OUT_TEST_MAX_SPEED, static_cast<std::uint32_t>(std::lround(test_run_.max_speed_kmh() * 10.0f)));
}

void Planter::refresh() {
    // the open screen first, so a full budget never delays it
    if (mask_ == DM_CALIBRATION) refresh_calibration();
    if (mask_ == DM_TEST_RUN) refresh_test_run();
    const bool on = motor_.running();
    screen_.number(VAR_MOTOR_PWM, static_cast<std::uint32_t>(std::lround(pwm_ * 100.0f)));
    screen_.text(OUT_MOTOR_TEST_STATE, 8, on ? "FOROG" : "\xC1LL");
    screen_.fill(OBJ_MOTOR_TEST_LED, ELLIPSE_FILL, on ? FILL_GREEN : FILL_GREY);
    screen_.number(OUT_MOTOR_TEST_HZ, static_cast<std::uint32_t>(std::lround(rate_.hz())));
    screen_.number(OUT_MOTOR_TEST_PULSES, test_pulses_);
    screen_.number(OUT_MOTOR_TEST_CUPS, static_cast<std::uint32_t>(std::lround(rate_.hz() * 10000.0f / settings_.get(IN_PULSES_PER_CUP))));

    for (const SettingDef &def : SETTINGS) screen_.number(def.id, settings_.get(def.id));
    screen_.number(OUT_CAL_OLD, settings_.get(IN_PULSES_PER_CUP));
    // plants / ha = 10000 m2 / (row spacing cm * spacing mm)
    screen_.number(OUT_SEEDS_PER_HA, static_cast<std::uint32_t>(
                                 std::lround(1e9f / (settings_.get(IN_ROW_SPACING) * settings_.get(IN_TARGET_SPACING)))));
    screen_.number(OUT_SPEED, static_cast<std::uint32_t>(std::lround(speed_kmh_ * 100.0f)));
    screen_.text(OUT_SPEED_SOURCE, 6, speed_source_text(speed_source_));
    screen_.text(OUT_WORK_SWITCH_TEXT, 5, work_down_ ? "LENT" : "FENT");
    screen_.fill(OBJ_WORK_SWITCH_LED, ELLIPSE_FILL, work_down_ ? FILL_GREEN : FILL_GREY);
    screen_.text(OUT_STATUS_TEXT, 9, stop_button() ? "  STOP" : "  TESZT");
    screen_.fill(OBJ_STATUS_BOX, RECTANGLE_FILL, stop_button() ? FILL_RED : FILL_ORANGE);
    screen_.text(OUT_MOTOR_STATE, 8, pwm_ > 0.0f ? "FOROG" : "\xC1LL");
    if (mask_ != DM_CALIBRATION) refresh_calibration();
    if (mask_ != DM_TEST_RUN) refresh_test_run();
    for (const Fixed &f : NOT_YET) screen_.number(f.id, f.value);
}

std::string Planter::status() const {
    char s[256];
    std::snprintf(s, sizeof(s),
                  "Verzió: %s\nTerminál: %s\nMotor: %s, PWM %.1f %%\nJeladó: %.0f imp/s, %lu imp\n"
                  "Munkakapcsoló: %s\nSebesség: %.1f km/h (%s)",
                  KRUMPLI_FW_VERSION, connected_ ? "csatlakozva" : "nincs", pwm_ > 0.0f ? "forog" : "áll", pwm_,
                  rate_.hz(), static_cast<unsigned long>(test_pulses_), work_down_ ? "lent" : "fent", speed_kmh_, speed_source_text(speed_source_));
    return s;
}

} // namespace krumpli
