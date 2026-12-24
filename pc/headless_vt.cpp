// A Virtual Terminal without a screen, for testing over the hub. It reads commands from the standard input:
// From the AgIsoStripTill project (MIT, same author), with the hold, press, show, speed and stop commands added.
//   key <code>          press a soft key (KEY_..._CODE in krumpli_pool_ids.hpp)
//   hold <code> <ms>    keep a soft key pressed
//   press <code>        press a soft key and send nothing more, as if the rest got lost
//   set <id> <value>    enter a value into an input object
//   get <id>            print a number, string or attribute-free object's value
//   mask                print the active mask
//   dump <file.iop>     save the pool as it is now, so vt-render can draw the live screen
//   stop <1|0>          press / release the "Stop all implement operations" button of the tractor
//   show <0|1>          0: show another machine, 1: show the implement again
//   speed <km/h>        be a tractor that sends this machine selected speed, -1: send nothing
//   wait <ms>
#include "isobus/hardware_integration/available_can_drivers.hpp"
#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/isobus_shortcut_button_interface.hpp"
#include "isobus/isobus/isobus_virtual_terminal_server.hpp"

#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <thread>

using namespace isobus;
using Client = std::shared_ptr<VirtualTerminalServerManagedWorkingSet>;

class HeadlessVT : public VirtualTerminalServer
{
public:
	explicit HeadlessVT(std::shared_ptr<InternalControlFunction> cf) :
	  VirtualTerminalServer(cf) {}
	using VirtualTerminalServer::update;
	~HeadlessVT() override { join_parsing_threads(); }
	bool get_is_enough_memory(std::uint32_t) const override { return true; }
	VTVersion get_version() const override { return VTVersion::Version4; }
	std::uint8_t get_number_of_navigation_soft_keys() const override { return 0; }
	std::uint8_t get_soft_key_descriptor_x_pixel_width() const override { return 60; }
	std::uint8_t get_soft_key_descriptor_y_pixel_height() const override { return 60; }
	std::uint8_t get_number_of_possible_virtual_soft_keys_in_soft_key_mask() const override { return 64; }
	std::uint8_t get_number_of_physical_soft_keys() const override { return 12; }
	std::uint16_t get_data_mask_area_size_x_pixels() const override { return 480; }
	std::uint16_t get_data_mask_area_size_y_pixels() const override { return 480; }
	void suspend_working_set(Client, std::uint8_t errors, std::uint16_t parent, std::uint16_t object, std::uint8_t poolErrors) override
	{
		std::cout << "POOL REFUSED errors " << int(errors) << " parent " << parent << " object " << object << " pool errors " << int(poolErrors) << std::endl;
	}
	SupportedWideCharsErrorCode get_supported_wide_chars(std::uint8_t, std::uint16_t, std::uint16_t, std::uint8_t &count, std::vector<std::uint8_t> &) override
	{
		count = 0;
		return SupportedWideCharsErrorCode::AnyOtherError;
	}
	std::vector<std::array<std::uint8_t, 7>> get_versions(NAME) override { return {}; }
	std::vector<std::array<std::uint8_t, 32>> get_extended_versions(NAME) override { return {}; }
	std::vector<std::uint8_t> get_supported_objects() const override
	{
		std::vector<std::uint8_t> all;
		for (std::uint8_t i = 0; i < 30; i++)
			all.push_back(i);
		return all;
	}
	std::vector<std::uint8_t> load_version(const std::vector<std::uint8_t> &, NAME) override { return {}; }
	bool save_version(const std::vector<std::uint8_t> &, const std::vector<std::uint8_t> &, NAME) override { return true; }
	bool delete_version(const std::vector<std::uint8_t> &, NAME) override { return true; }
	bool delete_all_versions(std::uint8_t, NAME) override { return true; }
	bool delete_object_pool(NAME) override { return true; }
	void handle_unexpected_working_set_shutdown(Client, UnexpectedShutdownReason) override { std::cout << "working set gone" << std::endl; }
	std::uint16_t abort_input(Client) override { return NULL_OBJECT_ID; }
	void object_pool_parse_finished(Client ws, bool success) override
	{
		std::cout << "pool parsed: " << (success ? "ok, " : "FAILED, ") << ws->get_object_tree().size() << " objects" << std::endl;
	}
	void select_working_set(Client ws) override
	{
		VirtualTerminalServer::select_working_set(ws);
	}
	/// As if the operator had switched to another machine
	void show_another()
	{
		activeWorkingSet = nullptr;
		activeWorkingSetMasterAddress = serverInternalControlFunction->get_address();
	}
	Client current() const
	{
		return managedWorkingSetList.empty() ? nullptr : managedWorkingSetList.front();
	}
};

int main(int argc, char **argv)
{
	auto driver = std::make_shared<ProemionCANLinkInterface>(argc > 1 ? argv[1] : "127.0.0.1:30000");
	CANHardwareInterface::set_number_of_can_channels(1);
	CANHardwareInterface::assign_can_channel_frame_handler(0, driver);
	if (!CANHardwareInterface::start() || !driver->get_is_valid())
	{
		std::cout << "no connection" << std::endl;
		return 1;
	}
	NAME name(0);
	name.set_arbitrary_address_capable(true);
	name.set_industry_group(2);
	name.set_function_code(static_cast<std::uint8_t>(NAME::Function::VirtualTerminal));
	name.set_identity_number(1);
	name.set_manufacturer_code(1407);
	auto cf = CANNetworkManager::CANNetwork.create_internal_control_function(name, 0, 0x26);
	{
		HeadlessVT vt(cf);
		vt.initialize();
		std::unique_ptr<ShortcutButtonInterface> stopButton; // only on the bus when it is used
		long speed_kmh = -1;
		auto nextSpeed = std::chrono::steady_clock::now();
		auto run = [&](int ms) {
			const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
			while (std::chrono::steady_clock::now() < end)
			{
				vt.update();
				if ((speed_kmh >= 0) && (std::chrono::steady_clock::now() >= nextSpeed))
				{
					nextSpeed = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
					const auto raw = static_cast<std::uint16_t>(speed_kmh * 10000 / 36); // 0.001 m/s
					const std::array<std::uint8_t, 8> data = { static_cast<std::uint8_t>(raw), static_cast<std::uint8_t>(raw >> 8), 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFD }; // no distance, forward
					CANNetworkManager::CANNetwork.send_can_message(0xF022, data.data(), 8, cf);
				}
				if (stopButton)
					stopButton->update();
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
		};
		std::string line;
		while (std::getline(std::cin, line))
		{
			std::istringstream in(line);
			std::string what, file;
			in >> what;
			auto ws = vt.current();
			long a = 0, b = 0;
			if ("wait" == what)
			{
				in >> a;
				run(a);
			}
			else if ("speed" == what)
			{
				in >> speed_kmh;
				run(300);
			}
			else if ("stop" == what)
			{
				in >> a;
				if (!stopButton)
				{
					stopButton = std::make_unique<ShortcutButtonInterface>(cf, true);
					stopButton->initialize();
				}
				using State = ShortcutButtonInterface::StopAllImplementOperationsState;
				stopButton->set_stop_all_implement_operations_state(a ? State::StopImplementOperations : State::PermitAllImplementsToOperationOn);
				run(300);
			}
			else if (!ws)
			{
				std::cout << "no working set" << std::endl;
			}
			else if ("key" == what)
			{
				in >> a;
				const auto id = static_cast<std::uint16_t>(4999 + a);
				vt.send_soft_key_activation_message(VirtualTerminalBase::KeyActivationCode::ButtonPressedOrLatched, id, 0, static_cast<std::uint8_t>(a), ws->get_control_function());
				run(50);
				vt.send_soft_key_activation_message(VirtualTerminalBase::KeyActivationCode::ButtonUnlatchedOrReleased, id, 0, static_cast<std::uint8_t>(a), ws->get_control_function());
				run(500);
			}
			else if ("press" == what)
			{
				in >> a;
				vt.send_soft_key_activation_message(VirtualTerminalBase::KeyActivationCode::ButtonPressedOrLatched, static_cast<std::uint16_t>(4999 + a), 0, static_cast<std::uint8_t>(a), ws->get_control_function());
				run(50);
			}
			else if ("show" == what)
			{
				in >> a;
				if (a)
					vt.select_working_set(ws);
				else
					vt.show_another();
				run(1500); // the VT status goes out every second
			}
			else if ("hold" == what)
			{
				in >> a >> b;
				const auto id = static_cast<std::uint16_t>(4999 + a);
				auto send = [&](VirtualTerminalBase::KeyActivationCode code) {
					vt.send_soft_key_activation_message(code, id, 0, static_cast<std::uint8_t>(a), ws->get_control_function());
				};
				send(VirtualTerminalBase::KeyActivationCode::ButtonPressedOrLatched);
				for (; b > 0; b -= 200)
				{
					run(static_cast<int>(std::min(b, 200L)));
					send(VirtualTerminalBase::KeyActivationCode::ButtonStillHeld);
				}
				send(VirtualTerminalBase::KeyActivationCode::ButtonUnlatchedOrReleased);
				run(300);
			}
			else if ("set" == what)
			{
				in >> a >> b;
				auto object = ws->get_object_by_id(static_cast<std::uint16_t>(a));
				if (auto n = std::dynamic_pointer_cast<InputNumber>(object))
					n->set_value(static_cast<std::uint32_t>(b));
				else if (auto l = std::dynamic_pointer_cast<InputList>(object))
					l->set_value(static_cast<std::uint8_t>(b));
				else if (auto t = std::dynamic_pointer_cast<InputBoolean>(object))
					t->set_value(static_cast<std::uint8_t>(b));
				vt.send_change_numeric_value_message(static_cast<std::uint16_t>(a), static_cast<std::uint32_t>(b), ws->get_control_function());
				run(300);
			}
			else if ("get" == what)
			{
				in >> a;
				auto object = ws->get_object_by_id(static_cast<std::uint16_t>(a));
				std::cout << a << " = ";
				if (auto o = std::dynamic_pointer_cast<OutputNumber>(object))
					std::cout << o->get_value();
				else if (auto n = std::dynamic_pointer_cast<InputNumber>(object))
					std::cout << n->get_value();
				else if (auto s = std::dynamic_pointer_cast<OutputString>(object))
					std::cout << s->get_value();
				std::cout << std::endl;
			}
			else if ("mask" == what)
			{
				std::cout << "mask " << std::static_pointer_cast<isobus::WorkingSet>(ws->get_working_set_object())->get_active_mask() << std::endl;
			}
			else if ("dump" == what)
			{
				in >> file;
				const auto data = ws->get_iop_raw_data_with_current_state(0);
				std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
				std::cout << "saved " << file << " " << data.size() << std::endl;
			}
		}
		CANHardwareInterface::stop();
	}
	return 0;
}
