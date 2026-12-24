#pragma once
// Every value the operator can type in on the VT, in the raw units of the object pool.
#include "krumpli_pool_ids.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace krumpli {

struct SettingDef {
    std::uint16_t id;
    std::uint32_t initial, minimum, maximum;   // the same as in tools/make_pool.py
};
constexpr SettingDef SETTINGS[] = {
    {krumpli_pool::IN_TARGET_SPACING, 300, 100, 800},
    {krumpli_pool::IN_ROW_SPACING, 75, 30, 200},
    {krumpli_pool::IN_ROW_COUNT, 4, 1, 24},
    {krumpli_pool::IN_SPACING_STEP, 10, 1, 100},
    {krumpli_pool::IN_START_ADVANCE, 0, 0, 500},
    {krumpli_pool::IN_SPEED_DEADBAND, 3, 0, 50},
    {krumpli_pool::IN_PULSES_PER_CUP, 12800, 100, 10000000},
    {krumpli_pool::IN_WORK_SWITCH_INVERT, 0, 0, 1},
    {krumpli_pool::IN_KP_POS, 150, 0, 5000},
    {krumpli_pool::IN_PI_KP, 80, 0, 5000},
    {krumpli_pool::IN_PI_KI, 250, 0, 5000},
    {krumpli_pool::IN_MAX_LAG, 15, 1, 100},
    {krumpli_pool::IN_CURRENT_LIMIT, 250, 10, 1000},
    {krumpli_pool::IN_SOFT_START, 500, 0, 5000},
    {krumpli_pool::IN_CAL_CUPS, 20, 10, 100},
    {krumpli_pool::IN_TEST_SPEED, 60, 5, 200},
    {krumpli_pool::IN_TEST_SPACING, 300, 100, 800},
    {krumpli_pool::IN_MOTOR_TEST_PWM, 200, 0, 1000},
};
constexpr std::size_t SETTING_COUNT = sizeof(SETTINGS) / sizeof(SETTINGS[0]);

class Settings {
public:
    Settings() {
        for (std::size_t i = 0; i < SETTING_COUNT; ++i) values_[i] = SETTINGS[i].initial;
    }
    std::uint32_t get(std::uint16_t id) const {
        for (std::size_t i = 0; i < SETTING_COUNT; ++i)
            if (SETTINGS[i].id == id) return values_[i];
        return 0;
    }
    /// False if there is no such setting or the value is out of range.
    bool set(std::uint16_t id, std::uint32_t value) {
        for (std::size_t i = 0; i < SETTING_COUNT; ++i) {
            if (SETTINGS[i].id != id) continue;
            if (value < SETTINGS[i].minimum || value > SETTINGS[i].maximum) return false;
            values_[i] = value;
            return true;
        }
        return false;
    }

private:
    std::array<std::uint32_t, SETTING_COUNT> values_{};
};

} // namespace krumpli
