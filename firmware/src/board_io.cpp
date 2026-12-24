#include "board_io.hpp"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"

#include <algorithm>
#include <cmath>

namespace board_io {
namespace {
constexpr gpio_num_t MOTOR_IN1 = GPIO_NUM_4, MOTOR_IN2 = GPIO_NUM_5, DRIVER_ENABLE = GPIO_NUM_13;
constexpr gpio_num_t ENCODER = GPIO_NUM_21, WORK = GPIO_NUM_40;
constexpr std::uint32_t PWM_HZ = 18000, PWM_MAX = 1023;
constexpr std::int64_t MIN_PERIOD_US = 400;   // up to 2.5 kHz
constexpr std::int64_t MIN_HIGH_US = 100;     // shorter highs are glitches on the slow optocoupler edges

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
int level = 1;
std::int64_t level_since = 0, last_edge = 0;
std::uint32_t pulses = 0, period = 0;

/// One pulse = high to low, after the signal was high long enough (from the seeder firmware).
void IRAM_ATTR encoder_isr(void *) {
    const std::int64_t t = esp_timer_get_time();
    const int now = gpio_ll_get_level(&GPIO, ENCODER) ? 1 : 0;
    portENTER_CRITICAL_ISR(&mux);
    const bool glitch = now == 0 && level_since != 0 && t - level_since < MIN_HIGH_US;
    if (now != level && !glitch) {
        level = now;
        level_since = t;
        if (now == 0 && (last_edge == 0 || t - last_edge >= MIN_PERIOD_US)) {
            if (last_edge != 0) period = static_cast<std::uint32_t>(std::min<std::int64_t>(t - last_edge, 0xFFFFFFFF));
            last_edge = t;
            ++pulses;
        }
    }
    portEXIT_CRITICAL_ISR(&mux);
}

bool output_low(gpio_num_t pin) {
    return gpio_reset_pin(pin) == ESP_OK && gpio_set_level(pin, 0) == ESP_OK &&
           gpio_set_direction(pin, GPIO_MODE_OUTPUT) == ESP_OK;
}
} // namespace

bool init() {
    bool ok = output_low(MOTOR_IN1);
    ok &= output_low(MOTOR_IN2);
    ok &= output_low(DRIVER_ENABLE);

    ledc_timer_config_t timer{};
    timer.speed_mode = LEDC_LOW_SPEED_MODE;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.timer_num = LEDC_TIMER_0;
    timer.freq_hz = PWM_HZ;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ok &= ledc_timer_config(&timer) == ESP_OK;
    ledc_channel_config_t channel{};
    channel.gpio_num = MOTOR_IN2;
    channel.speed_mode = LEDC_LOW_SPEED_MODE;
    channel.channel = LEDC_CHANNEL_0;
    channel.timer_sel = LEDC_TIMER_0;
    ok &= ledc_channel_config(&channel) == ESP_OK;

    gpio_config_t input{};
    input.pin_bit_mask = 1ULL << WORK;
    input.mode = GPIO_MODE_INPUT;
    input.pull_up_en = GPIO_PULLUP_ENABLE;
    ok &= gpio_config(&input) == ESP_OK;
    input.pin_bit_mask = 1ULL << ENCODER;
    input.intr_type = GPIO_INTR_ANYEDGE;
    ok &= gpio_config(&input) == ESP_OK;
    level = gpio_get_level(ENCODER) ? 1 : 0;
    ok &= gpio_install_isr_service(0) == ESP_OK;
    ok &= gpio_isr_handler_add(ENCODER, encoder_isr, nullptr) == ESP_OK;
    return ok;
}

void set_motor(float pct) {
    static std::uint32_t written = 0;
    const auto duty = static_cast<std::uint32_t>(std::lround(std::clamp(pct, 0.0f, 100.0f) / 100.0f * PWM_MAX));
    if (duty == written) return;
    gpio_set_level(DRIVER_ENABLE, duty > 0 ? 1 : 0);   // Cytron enable on older boards, not connected on new ones
    if (ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty) == ESP_OK &&
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0) == ESP_OK)
        written = duty;
}

krumpli::PulseSample take_encoder() {
    krumpli::PulseSample s;
    portENTER_CRITICAL(&mux);
    s.count = pulses;
    pulses = 0;
    s.last_period_us = period;
    const std::int64_t last = last_edge;
    portEXIT_CRITICAL(&mux);
    if (last != 0)
        s.us_since_last = static_cast<std::uint32_t>(std::clamp<std::int64_t>(esp_timer_get_time() - last, 0, 0xFFFFFFFE));
    return s;
}

bool work_contact() { return gpio_get_level(WORK) == 0; }

} // namespace board_io
