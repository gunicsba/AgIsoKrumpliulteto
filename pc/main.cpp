// The potato planter on a PC: the firmware's code with a simulated machine, on the bus of can-tcp-hub.
#include "keyboard.hpp"
#include "plant.hpp"
#include "planter.hpp"

#include "agiso_implement/implement_runtime.hpp"
#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/hardware_integration/proemion_canlink_interface.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/can_stack_logger.hpp"
#include "isobus/utility/system_timing.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

extern const unsigned char KRUMPLI_POOL[];
extern const unsigned int KRUMPLI_POOL_SIZE;

namespace {
std::atomic_bool running{true};

class Logger : public isobus::CANStackLogger {
    void sink_CAN_stack_log(LoggingLevel, const std::string &text) override { std::cout << text << std::endl; }
};

class SimulatedHal : public krumpli::Hal {
public:
    Plant plant;
    void set_motor(float pct) override { pwm_ = pct; }
    krumpli::PulseSample take_encoder() override {
        const auto now = Clock::now();
        const float dt = std::chrono::duration<float>(now - last_).count();
        last_ = now;
        return plant.step(dt, pwm_);
    }
    bool work_contact() override { return plant.lowered; }

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point last_ = Clock::now();
    float pwm_ = 0.0f;
};
} // namespace

int main(int argc, char **argv) {
    std::string address = "127.0.0.1:30004";   // the hub's last port by default; all of them are the same bus
    for (int i = 1; i < argc; ++i) {
        if (std::string("--interface") == argv[i] && i + 1 < argc) {
            address = argv[++i];
        } else {
            std::cout << "Options: --interface <hub or CANlink IP[:port]>\n";
            return 1;
        }
    }
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    keep_console_running();
    std::signal(SIGINT, [](int) { running = false; });

    static Logger logger;
    isobus::CANStackLogger::set_can_stack_logger_sink(&logger);
    isobus::CANStackLogger::set_log_level(isobus::CANStackLogger::LoggingLevel::Info);
    auto driver = std::make_shared<isobus::ProemionCANLinkInterface>(address);
    isobus::CANHardwareInterface::set_number_of_can_channels(1);
    isobus::CANHardwareInterface::assign_can_channel_frame_handler(0, driver);
    if (!isobus::CANHardwareInterface::start() || !driver->get_is_valid()) {
        std::cout << "Nincs kapcsolat: " << address << ". Fut a hub? / No connection, is the hub running?" << std::endl;
        return 1;
    }

    SimulatedHal hal;
    Plant &plant = hal.plant;
    // not the seeder's number, so both can be on one bus
    krumpli::Planter planter(hal, krumpli::Settings(), {0x16B01, "PC", "PC"}, KRUMPLI_POOL, KRUMPLI_POOL_SIZE);
    agiso::ImplementRuntime runtime(planter);
    if (!runtime.start(0)) {
        std::cout << "The implement did not start" << std::endl;
        return 1;
    }
    std::cout << "Krumpliültető " << KRUMPLI_FW_VERSION << ", virtuális munkagép / virtual potato planter\n"
              << "m  munkakapcsoló LENT / FENT   work switch lowered / lifted\n"
              << "e  elakadás be / ki            jam on / off\n"
              << "a  állapot                     status\n"
              << "A beállítások nem mentődnek. Ctrl+C: kilépés / settings are not saved, Ctrl+C quits\n" << std::endl;

    // without a console (tests) the same keys come as lines
    Keyboard keyboard;
    std::mutex lock;
    std::string typed;
    if (!keyboard.is_console()) {
        std::thread([&] {
            for (std::string line; std::getline(std::cin, line);) {
                const std::lock_guard<std::mutex> g(lock);
                typed += line;
            }
        }).detach();
    }

    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        std::string keys;
        for (int key = keyboard.read(); key >= 0; key = keyboard.read()) keys += static_cast<char>(key);
        {
            const std::lock_guard<std::mutex> g(lock);
            keys += typed;
            typed.clear();
        }
        for (const char key : keys) {
            if (key == 3) running = false;   // Ctrl+C, which some consoles hand over as a key
            if (key == 'm') plant.lowered = !plant.lowered;
            if (key == 'e') plant.jammed = !plant.jammed;
            if (key == 'm') std::cout << "Munkakapcsoló: " << (plant.lowered ? "LENT" : "FENT") << std::endl;
            if (key == 'e') std::cout << "Elakadás: " << (plant.jammed ? "be" : "ki") << std::endl;
            if (key == 'a') std::cout << planter.status() << "\nCsészék: " << plant.cups() << std::endl;
        }
        runtime.update();
    }
    runtime.stop();
    isobus::CANHardwareInterface::stop();
    std::cout.flush();
    std::_Exit(0);   // do not wait for the stack's threads
}
