// The strip-till as an implement of AgIsoImplementBase: its screens, its values in the Task Controller, and the
// tractor's PTO and hitch. The base does the address, diagnostics, connections, area and the safe state.
#pragma once
#include "../core/control.hpp"

#include "agiso_implement/implement.hpp"
#include "isobus/isobus/can_message.hpp"

#include <map>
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

class App : public agiso::Implement
{
public:
	App(Hal &hal, bool english);
	~App() override;

	agiso::Identity identity() const override;
	agiso::Capabilities capabilities() const override;
	void enter_safe_state(agiso::SafeReason reason) override;
	void tick(const agiso::Inputs &in) override; // call ImplementRuntime::update() every 5-10 ms, the valve pulses need it

	void on_start(agiso::ImplementRuntime &runtimeToUse) override;
	void on_address_claimed(std::uint8_t address) override;

	agiso::Geometry geometry() const override;
	bool read_work_switch() override;
	std::vector<std::string> languages() const override;
	std::string translate(const std::string &text, const std::string &language) const override;

	agiso::ObjectPool object_pool(const std::string &language) const override;
	void on_vt_connected() override;
	void on_vt_event(const agiso::VtEvent &event) override;

	bool extend_ddop(isobus::DeviceDescriptorObjectPool &pool, const std::string &language) const override;
	bool tc_read(std::uint16_t element, std::uint16_t ddi, std::int32_t &value) override;
	bool tc_write(std::uint16_t element, std::uint16_t ddi, std::int32_t value) override;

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
		BusValue rearPto, frontPto, rearHitch;
		bool hitchInWork = false;
		std::uint32_t vtStatusTime = 0; // of the VT we are connected to
		std::uint32_t otherVtStatusTime = 0;
	};

	static void on_can_message(const isobus::CANMessage &message, void *parent);

	bool fresh(const BusValue &value) const;
	const char *speed_source(agiso::SpeedSource source) const;
	void find_replaced_vt(std::uint32_t now);
	std::map<std::uint16_t, Setting> page_settings();
	void stop_outputs();
	void switch_control();
	void switch_test();
	void handle_key(std::uint8_t code);
	void step_page(int step);
	void settings_changed();
	void save_settings(std::uint32_t now);
	void report_faults();
	void report_to_tc();
	void show(const agiso::Inputs &in);
	void show_main(const agiso::Inputs &in);
	void show_calibration();
	void show_test();
	void show_bus(const agiso::Inputs &in);
	void show_state(std::uint16_t box, std::uint16_t string, bool on, const char *onText, std::uint16_t onFill);
	void show_mask(std::uint16_t mask);
	void number(std::uint16_t id, std::int32_t value);
	void text(std::uint16_t id, std::string value, std::size_t length);
	void fill(std::uint16_t id, std::uint16_t fillObject);
	void led(std::uint16_t id, bool on);
	void update_alarm();
	int fault_to_show();
	void show_fault(int input);
	void check_speed(const agiso::Inputs &in);

	Hal &hal;
	const bool english;
	agiso::ImplementRuntime *runtime = nullptr;

	std::mutex receivedMutex; // the CAN thread writes received, tick() copies it to tractor
	TractorData received;
	TractorData tractor;
	std::uint32_t claimRequestTime = 0;
	float speed = 0; // km/h
	float pto = 0; // rpm
	float revsPerArea = 0; // 1/m2
	std::uint32_t lastSlowTick = 0;

	std::uint16_t mask = 0;
	std::uint16_t alarmShown = 0; // the alarm mask on the screen, 0: none
	std::uint32_t acknowledged = 0; // bits of the faults the driver has seen
	bool speedSeen = false; // since the start: without a tractor on a bench there is nothing to lose
	bool speedLost = false; // while the control is on
	bool speedLossAcknowledged = false;
	Fault reported[ANALOGS] = {}; // in the diagnostic messages
	int calChannel = 0;
	int outCircuit = 0;
	bool saveNeeded = false;
	std::uint32_t saveTime = 0;
	bool geometryEdited = false; // the base still uses the old one

	std::map<std::uint16_t, std::int32_t> sentNumbers;
	std::map<std::uint16_t, std::string> sentTexts;
	std::map<std::uint16_t, std::uint16_t> sentFills;
	int sendBudget = 0;
	std::int32_t lastTc[CIRCUITS * 2 + 2] = {};
};
