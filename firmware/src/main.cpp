// Potato planter controller, ESP32S3 RCv1.7. VT screens, motor test, calibration, test run, WiFi update. It does not plant yet.
#include "board_io.hpp"
#include "ota_web.hpp"
#include "planter.hpp"
#include "storage.hpp"

#include "agiso_implement/implement_runtime.hpp"
#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/hardware_integration/twai_plugin.hpp"
#include "isobus/isobus/can_stack_logger.hpp"
#include "isobus/utility/system_timing.hpp"

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstdio>

extern "C" const std::uint8_t pool_start[] asm("_binary_krumpliulteto_iop_start");
extern "C" const std::uint8_t pool_end[] asm("_binary_krumpliulteto_iop_end");

namespace {
constexpr const char *TAG = "KRUMPLI";
constexpr int CYCLE_MS = 20;

class StackLogger final : public isobus::CANStackLogger {
    void sink_CAN_stack_log(LoggingLevel level, const std::string &text) override {
        if (level >= LoggingLevel::Error) ESP_LOGE("ISOBUS", "%s", text.c_str());
        else ESP_LOGI("ISOBUS", "%s", text.c_str());
    }
};
StackLogger stack_logger;

class BoardHal final : public krumpli::Hal {
public:
    explicit BoardHal(bool io_ok) : io_ok_(io_ok) {}
    void set_motor(float pct) override { board_io::set_motor(io_ok_ && !ota_web::busy() ? pct : 0.0f); }
    krumpli::PulseSample take_encoder() override { return board_io::take_encoder(); }
    bool work_contact() override { return board_io::work_contact(); }
    bool motor_locked() override { return ota_web::busy(); }

private:
    const bool io_ok_;
};

/// From the MAC address, so two panels do not have the same NAME on the bus.
krumpli::Unit this_unit() {
    std::uint8_t mac[6] = {};
    if (esp_efuse_mac_get_default(mac) != ESP_OK) ESP_LOGE(TAG, "No MAC address");
    char serial[13];
    std::snprintf(serial, sizeof(serial), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    const std::uint32_t low = (static_cast<std::uint32_t>(mac[3]) << 16) | (static_cast<std::uint32_t>(mac[4]) << 8) | mac[5];
    return {low & 0x1FFFFF, serial, "ESP32S3 RCv1.7"};
}
} // namespace

extern "C" void app_main() {
    const bool io_ok = board_io::init();   // motor off first
    ESP_LOGI(TAG, "Version %s, reset reason %d", KRUMPLI_FW_VERSION, static_cast<int>(esp_reset_reason()));
    if (!io_ok) ESP_LOGE(TAG, "I/O init failed");

    krumpli::Settings settings;
    if (storage::init()) storage::load(settings);
    else ESP_LOGE(TAG, "NVS init failed");

    const bool web_ok = ota_web::start();
    if (!web_ok) ESP_LOGE(TAG, "WiFi / web start failed");

    const twai_general_config_t general = TWAI_GENERAL_CONFIG_DEFAULT(
        static_cast<gpio_num_t>(board_io::CAN_TX), static_cast<gpio_num_t>(board_io::CAN_RX), TWAI_MODE_NORMAL);
    const twai_timing_config_t timing = TWAI_TIMING_CONFIG_250KBITS();
    const twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    auto can = std::make_shared<isobus::TWAIPlugin>(&general, &timing, &filter);
    isobus::CANStackLogger::set_can_stack_logger_sink(&stack_logger);
    isobus::CANStackLogger::set_log_level(isobus::CANStackLogger::LoggingLevel::Info);
    isobus::CANHardwareInterface::set_number_of_can_channels(1);
    isobus::CANHardwareInterface::assign_can_channel_frame_handler(0, can);
    const bool can_ok = isobus::CANHardwareInterface::start() && can->get_is_valid();
    if (!can_ok) ESP_LOGE(TAG, "CAN start failed");

    static BoardHal hal(io_ok);
    static krumpli::Planter planter(hal, settings, this_unit(), pool_start, static_cast<std::uint32_t>(pool_end - pool_start));
    static agiso::ImplementRuntime runtime(planter);
    if (can_ok && !runtime.start(0)) ESP_LOGE(TAG, "ISOBUS start failed");

    // WiFi is what the next update needs; without it the bootloader goes back to the previous firmware
    if (web_ok) ota_web::confirm_running_firmware();

    // if this loop ever stops, the watchdog restarts the board and the motor output goes off
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
    TickType_t wake = xTaskGetTickCount();
    for (unsigned tick = 0;; ++tick) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(CYCLE_MS));
        esp_task_wdt_reset();
        const std::uint32_t now = isobus::SystemTiming::get_timestamp_ms();
        const bool ota = ota_web::busy();
        runtime.update();   // the motor is off while an update runs, see BoardHal
        ota_web::report(planter.moving(), ota, planter.status());
        if (!ota && planter.take_settings_to_save(now) && !storage::save(planter.settings())) ESP_LOGE(TAG, "Saving settings failed");

        if (can_ok && tick % 50 == 0) {   // recover from bus off, e.g. when the board starts without a terminal
            twai_status_info_t st{};
            if (twai_get_status_info(&st) == ESP_OK) {
                if (st.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery();
                else if (st.state == TWAI_STATE_STOPPED) twai_start();
            }
        }
    }
}
