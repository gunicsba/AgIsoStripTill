// The strip-till ECU on a PC, with a simulated machine. "--tractor" runs a simulated tractor instead.
#include "../app/app.hpp"
#include "plant.hpp"

#include "isobus/hardware_integration/available_can_drivers.hpp"
#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/can_stack_logger.hpp"

#include <csignal>
#include <iostream>
#include <sstream>
#include <thread>

using namespace isobus;

namespace
{
	std::atomic_bool running{ true };
	std::mutex lineMutex;
	std::vector<std::string> lines;

	class Logger : public CANStackLogger
	{
	public:
		void sink_CAN_stack_log(LoggingLevel, const std::string &message) override { std::cout << message << std::endl; }
	};

	void read_lines()
	{
		std::string line;
		while (std::getline(std::cin, line))
		{
			const std::lock_guard<std::mutex> lock(lineMutex);
			lines.push_back(line);
		}
	}

	std::vector<std::string> take_lines()
	{
		const std::lock_guard<std::mutex> lock(lineMutex);
		std::vector<std::string> result;
		result.swap(lines);
		return result;
	}

	void run_tractor()
	{
		NAME name(0);
		name.set_arbitrary_address_capable(true);
		name.set_industry_group(2);
		name.set_device_class(1);
		name.set_function_code(static_cast<std::uint8_t>(NAME::Function::TractorECU));
		name.set_identity_number(76);
		name.set_manufacturer_code(1407);
		auto ecu = CANNetworkManager::CANNetwork.create_internal_control_function(name, 0);
		SpeedMessagesInterface speeds(ecu, true, true, true, false);
		speeds.initialize();
		float speed = 8, pto = 540, hitch = 10;
		double distance = 0;
		std::cout << "Commands: speed <km/h>, pto <rpm>, hitch <%>\n";
		while (running)
		{
			for (const auto &line : take_lines())
			{
				std::istringstream in(line);
				std::string what;
				float value = 0;
				in >> what >> value;
				value = std::max(0.0f, value);
				if ("speed" == what)
					speed = std::min(value, 60.0f);
				else if ("pto" == what)
					pto = std::min(value, 2000.0f);
				else if ("hitch" == what)
					hitch = std::min(value, 100.0f);
				std::cout << "speed " << speed << " km/h, pto " << pto << " rpm, hitch " << hitch << " %" << std::endl;
			}
			const auto speedRaw = static_cast<std::uint16_t>(speed / 0.0036f);
			distance += speed / 3.6 * 0.1 * 1000;
			speeds.wheelBasedSpeedTransmitData.set_machine_speed(speedRaw);
			speeds.wheelBasedSpeedTransmitData.set_machine_distance(static_cast<std::uint32_t>(distance));
			speeds.groundBasedSpeedTransmitData.set_machine_speed(speedRaw);
			speeds.groundBasedSpeedTransmitData.set_machine_distance(static_cast<std::uint32_t>(distance));
			speeds.machineSelectedSpeedTransmitData.set_machine_speed(speedRaw);
			speeds.machineSelectedSpeedTransmitData.set_machine_distance(static_cast<std::uint32_t>(distance));
			speeds.update();
			const auto ptoRaw = static_cast<std::uint16_t>(pto * 8);
			const std::uint8_t ptoData[8] = { static_cast<std::uint8_t>(ptoRaw), static_cast<std::uint8_t>(ptoRaw >> 8), 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
			const std::uint8_t hitchData[8] = { static_cast<std::uint8_t>(hitch / 0.4f), static_cast<std::uint8_t>((hitch < 50 ? 0x40 : 0x00) | 0x3F), 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
			CANNetworkManager::CANNetwork.send_can_message(65091, ptoData, 8, ecu, nullptr, CANIdentifier::CANPriority::Priority3);
			CANNetworkManager::CANNetwork.send_can_message(65093, hitchData, 8, ecu, nullptr, CANIdentifier::CANPriority::Priority3);
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	}

	void run_implement(bool english, const char *settings)
	{
		SimulatedHal hal;
		hal.fileName = settings;
		App app(hal, english);
		hal.config = &app.config; // which output belongs to which cylinder
		app.start();
		std::cout << "Commands: supply <bar>, ain <0-3> <mV or -1>, sensor <0-3> <0|1>, din <0-2> <0|1>, flow <0|1> <Hz>\n";
		int count = 0;
		while (running)
		{
			for (const auto &line : take_lines())
			{
				std::istringstream in(line);
				std::string what;
				float a = 0, b = 0;
				in >> what >> a >> b;
				const int i = static_cast<int>(a);
				if ("supply" == what)
					hal.supply = a;
				else if ("ain" == what && i >= 0 && i < ANALOGS)
					hal.forced[i] = static_cast<int>(b);
				else if ("sensor" == what && i >= 0 && i < ANALOGS)
					hal.connected[i] = 0 != b;
				else if ("din" == what && i >= 0 && i < DIGITALS)
					hal.digital[i] = 0 != b;
				else if ("flow" == what && i >= 0 && i < FLOWS)
					hal.flow[i] = b;
				else
					std::cout << "?" << std::endl;
			}
			hal.step(0.01f);
			app.control();
			if (0 == ++count % 10)
			{
				app.update();
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
			}
}

int main(int argc, char **argv)
{
	std::string address = "127.0.0.1:30000", settings = "strip_till_settings.bin";
	bool english = false, tractor = false, verbose = false;
	for (int i = 1; i < argc; i++)
	{
		const std::string argument = argv[i];
		if ("--tractor" == argument)
			tractor = true;
		else if ("--verbose" == argument)
			verbose = true;
		else if ("--lang" == argument && i + 1 < argc)
			english = std::string("en") == argv[++i];
		else if ("--interface" == argument && i + 1 < argc)
			address = argv[++i];
		else
		{
			std::cout << "Options: --interface <hub or CANlink IP[:port]>  --lang hu|en  --tractor  --verbose\n";
			return 1;
		}
	}
	std::signal(SIGINT, [](int) { running = false; });

	Logger logger;
	CANStackLogger::set_can_stack_logger_sink(&logger);
	CANStackLogger::set_log_level(verbose ? CANStackLogger::LoggingLevel::Debug : CANStackLogger::LoggingLevel::Info);
	auto driver = std::make_shared<ProemionCANLinkInterface>(address);
	CANHardwareInterface::set_number_of_can_channels(1);
	CANHardwareInterface::assign_can_channel_frame_handler(0, driver);
	if (!CANHardwareInterface::start() || !driver->get_is_valid())
	{
		std::cout << "No connection to " << address << ". Is the hub running?" << std::endl;
		return 1;
	}
	std::thread(read_lines).detach();
	if (tractor)
		run_tractor();
	else
		run_implement(english, settings.c_str());
	CANHardwareInterface::stop();
	return 0;
}
