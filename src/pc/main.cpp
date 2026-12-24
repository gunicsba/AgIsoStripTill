// The strip-till ECU on a PC, with a simulated machine. "--tractor" runs a simulated tractor instead.
#include "../app/app.hpp"
#include "keyboard.hpp"
#include "plant.hpp"

#include "agiso_implement/implement_runtime.hpp"

#include "isobus/hardware_integration/available_can_drivers.hpp"
#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/can_stack_logger.hpp"
#include "isobus/isobus/isobus_speed_distance_messages.hpp"

#include <csignal>
#include <iomanip>
#include <iostream>
#include <random>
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
		bool sendSpeed = true;
		double distance = 0;
		// On a console every key press changes a value by a random step, like a real tractor would drift.
		// Without one (tests, scripts) it reads lines: speed 8, pto 540, hitch 10
		Keyboard keyboard;
		std::mt19937 generator(std::random_device{}());
		auto step = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(generator); };
		auto show = [&]() {
			std::cout << "\r" << std::fixed << std::setprecision(1) << "speed " << speed << (sendSpeed ? " km/h   PTO " : " km/h (not sent)   PTO ") << std::setprecision(0) << pto << " rpm   hitch " << hitch << " %      "
			          << (keyboard.is_console() ? "" : "\n") << std::flush;
		};
		if (keyboard.is_console())
		{
			std::cout << "S / s   speed  + / -\nP / p   PTO    + / -\nH / h   hitch  up / down\n0       stop (speed 0)\nX / x   speed signal off / on\n\n";
		}
		else
		{
			std::thread(read_lines).detach();
		}
		show();
		while (running)
		{
			bool changed = false;
			for (int key = keyboard.read(); key >= 0; key = keyboard.read())
			{
				changed = true;
				switch (key)
				{
					case 'S':
						speed += step(0.2f, 0.4f);
						break;
					case 's':
						speed -= step(0.2f, 0.4f);
						break;
					case 'P':
						pto += step(200, 400);
						break;
					case 'p':
						pto -= step(200, 400);
						break;
					case 'H':
						hitch += step(5, 15);
						break;
					case 'h':
						hitch -= step(5, 15);
						break;
					case '0':
						speed = 0;
						break;
					case 'X':
					case 'x':
						sendSpeed = ('x' == key);
						break;
					case 3: // Ctrl+C, which some consoles hand over as a key
						running = false;
						break;
					default:
						changed = false;
						break;
				}
			}
			for (const auto &line : take_lines())
			{
				std::istringstream in(line);
				std::string what;
				float value = 0;
				in >> what >> value;
				if ("speed" == what)
					speed = value;
				else if ("signal" == what)
					sendSpeed = 0 != value;
				else if ("pto" == what)
					pto = value;
				else if ("hitch" == what)
					hitch = value;
				changed = true;
			}
			speed = std::max(0.0f, std::min(speed, 60.0f));
			pto = std::max(0.0f, std::min(pto, 1200.0f));
			hitch = std::max(0.0f, std::min(hitch, 100.0f));
			if (changed)
			{
				show();
			}
			if (sendSpeed)
			{
				const auto speedRaw = static_cast<std::uint16_t>(speed / 0.0036f);
				distance += speed / 3.6 * 0.1 * 1000;
				speeds.wheelBasedSpeedTransmitData.set_machine_speed(speedRaw);
				speeds.wheelBasedSpeedTransmitData.set_machine_distance(static_cast<std::uint32_t>(distance));
				speeds.groundBasedSpeedTransmitData.set_machine_speed(speedRaw);
				speeds.groundBasedSpeedTransmitData.set_machine_distance(static_cast<std::uint32_t>(distance));
				speeds.machineSelectedSpeedTransmitData.set_machine_speed(speedRaw);
				speeds.machineSelectedSpeedTransmitData.set_machine_distance(static_cast<std::uint32_t>(distance));
				speeds.update();
			}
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
		agiso::ImplementRuntime runtime(app);
		if (!runtime.start(0))
		{
			return; // the log says why
		}
		std::cout << "Commands: supply <bar>, ain <0-3> <mV or -1>, sensor <0-3> <0|1>, din <0-2> <0|1>, flow <0|1> <Hz>\n";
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
			runtime.update();
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
			}
}

int main(int argc, char **argv)
{
	std::string address, settings = "strip_till_settings.bin";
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
	if (address.empty())
	{
		// The hub puts all its ports on one bus. One port per program just makes its log easier to read:
		// 30000 VT, 30001 TC, 30002 implement, 30003 tractor
		address = tractor ? "127.0.0.1:30003" : "127.0.0.1:30002";
	}
	keep_console_running();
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
	if (tractor)
	{
		run_tractor();
	}
	else
	{
		std::thread(read_lines).detach();
		run_implement(english, settings.c_str());
	}
	CANHardwareInterface::stop();
	return 0;
}
