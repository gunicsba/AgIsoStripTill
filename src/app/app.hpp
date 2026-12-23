// The ISOBUS side: VT screens, Task Controller client and the tractor's messages.
#pragma once
#include "../core/control.hpp"

#include "isobus/isobus/can_internal_control_function.hpp"
#include "isobus/isobus/isobus_diagnostic_protocol.hpp"
#include "isobus/isobus/isobus_speed_distance_messages.hpp"
#include "isobus/isobus/isobus_task_controller_client.hpp"
#include "isobus/isobus/isobus_virtual_terminal_client.hpp"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// A value from the bus with its age
struct BusValue
{
	float value = 0;
	std::uint32_t time = 0;
	bool seen = false;
};

class App
{
public:
	App(Hal &hal, bool english);
	~App();
	void start(); // the CAN hardware must run already
	void control(); // call it every 5-10 ms
	void update(); // call it every 50-100 ms: screens, TC values

	Config config;
	Controller controller;

private:
	struct Setting
	{
		std::int32_t *value;
		std::int32_t offset; // VT value = value + offset
	};
	struct TractorData
	{
		BusValue ground, wheel, machine, rearPto, frontPto, rearHitch;
		bool hitchInWork = false;
	};
	struct Event
	{
		bool isKey;
		std::uint16_t id;
		std::uint32_t value;
	};

	static void on_can_message(const isobus::CANMessage &message, void *parent);
	static bool on_tc_request(std::uint16_t element, std::uint16_t ddi, std::int32_t &value, void *parent);
	static bool on_tc_command(std::uint16_t element, std::uint16_t ddi, std::int32_t value, void *parent);

	bool fresh(const BusValue &value) const;
	void find_replaced_vt(std::uint32_t now);
	void read_speed(const char *&source);
	std::map<std::uint16_t, Setting> page_settings();
	void handle(const Event &event);
	void handle_key(std::uint8_t code);
	void show_mask(std::uint16_t mask);
	void number(std::uint16_t id, std::int32_t value, bool force = false);
	void text(std::uint16_t id, std::string value, std::size_t length);
	void fill(std::uint16_t id, std::uint16_t fillObject);
	void update_alarm();
	void leave_test();

	Hal &hal;
	const bool english;
	std::recursive_mutex mutex; // the stack calls back from its own threads
	std::vector<Event> events;

	std::shared_ptr<isobus::InternalControlFunction> ecu;
	std::shared_ptr<isobus::VirtualTerminalClient> vt;
	std::shared_ptr<isobus::TaskControllerClient> tc;
	std::unique_ptr<isobus::DiagnosticProtocol> diagnostics;
	std::unique_ptr<isobus::SpeedMessagesInterface> speedMessages;

	TractorData tractor;
	std::uint32_t vtStatusTime = 0; // of the VT we are connected to
	std::uint32_t otherVtStatusTime = 0;
	std::uint32_t claimRequestTime = 0;
	float speed = 0; // km/h
	float pto = 0; // rpm
	float revsPerArea = 0; // 1/m2
	double area = 0; // m2
	bool working = false;
	std::uint32_t lastArea = 0;

	std::uint16_t mask = 0;
	bool alarmShown = false;
	std::uint32_t acknowledged = 0; // bits of the faults the driver has seen
	int calChannel = 0;
	int outCircuit = 0;
	bool wasConnected = false;
	bool saveNeeded = false;
	std::uint32_t saveTime = 0;

	std::map<std::uint16_t, std::int32_t> sentNumbers;
	std::map<std::uint16_t, std::string> sentTexts;
	std::map<std::uint16_t, std::uint16_t> sentFills;
	int sendBudget = 0;
	std::int32_t lastTc[CIRCUITS * 2 + 3] = {};
};
