#include "app.hpp"
#include "ddop.hpp"

#include "agiso_implement/implement_runtime.hpp"
#include "isobus/isobus/can_general_parameter_group_numbers.hpp"
#include "isobus/isobus/can_network_manager.hpp"
#include "isobus/isobus/can_parameter_group_number_request_protocol.hpp"
#include "isobus/isobus/isobus_standard_data_description_indices.hpp"
#include "pool_data.hpp"
#include "pool_ids.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace isobus;

namespace
{
	constexpr std::uint32_t PGN_REAR_PTO = 65091; // output shaft speed: bytes 1-2, 0.125 rpm
	constexpr std::uint32_t PGN_FRONT_PTO = 65092;
	constexpr std::uint32_t PGN_REAR_HITCH = 65093; // position: byte 1, 0.4 %; in-work: byte 2, bits 7-8
	constexpr std::uint32_t PGN_VT_TO_ECU = static_cast<std::uint32_t>(CANLibParameterGroupNumber::VirtualTerminalToECU);
	constexpr std::uint32_t LISTENED_PGNS[] = { PGN_REAR_PTO, PGN_FRONT_PTO, PGN_REAR_HITCH, PGN_VT_TO_ECU };
	constexpr std::uint32_t BUS_TIMEOUT_MS = 1500;
	constexpr std::uint32_t SLOW_TICK_MS = 100; // screens and TC values
	constexpr std::uint32_t SAVE_DELAY_MS = 2000;
	constexpr std::uint8_t VT_STATUS = 0xFE;
	constexpr std::uint32_t VT_SILENT_MS = 4000; // the status comes every second
	constexpr std::uint32_t CLAIM_REQUEST_INTERVAL_MS = 3000;
	constexpr std::uint32_t FIRST_FAULT_SPN = 520192; // 0x7F000, from the range for the manufacturer's own; one per analog input
	constexpr std::int32_t PASCAL_PER_BAR = 100000;
	constexpr std::int32_t Y_OFFSET = 50000;
	constexpr std::int32_t PRESSURE_OFFSET = 10000; // so that a pressure below 0 can be shown while calibrating

	std::uint16_t ddi(DataDescriptionIndex index)
	{
		return static_cast<std::uint16_t>(index);
	}

	std::int32_t round_to_int(double value)
	{
		return static_cast<std::int32_t>(std::lround(value));
	}

	std::int32_t not_negative(std::int32_t value)
	{
		return std::max<std::int32_t>(0, value);
	}

	int sensor_of(const CircuitConfig &circuit)
	{
		return std::max(0, std::min<int>(circuit.sensor, ANALOGS - 1));
	}

	agiso::ImplementRuntime::TroubleCode trouble_code(int input, Fault fault)
	{
		using Failure = DiagnosticProtocol::FailureModeIdentifier;
		const Failure failure = (Fault::High == fault) ? Failure::DataValidAboveNormalMostSevere : ((Fault::Low == fault) ? Failure::DataValidBelowNormalMostSevere : Failure::RootCauseNotKnown);
		return { FIRST_FAULT_SPN + static_cast<std::uint32_t>(input), failure, DiagnosticProtocol::LampStatus::None };
	}
}

App::App(Hal &halToUse, bool useEnglish) :
  controller(halToUse, config), hal(halToUse), english(useEnglish)
{
	hal.load(config);
}

App::~App()
{
	if (nullptr != runtime)
	{
		for (std::uint32_t pgn : LISTENED_PGNS)
		{
			CANNetworkManager::CANNetwork.remove_any_control_function_parameter_group_number_callback(pgn, on_can_message, this);
		}
	}
	controller.all_off();
}

// --- What the base asks ----------------------------------------------------------------------

agiso::Identity App::identity() const
{
	agiso::Identity id;
	id.manufacturerCode = 1407; // the AgIsoStack++ examples' code: for the bench, not for sale
	id.identityNumber = hal.unitNumber();
	id.deviceClass = 2; // tillage
	id.functionCode = static_cast<std::uint8_t>(NAME::Function::RateControl);
	id.preferredAddress = hal.loadAddress();
	id.partNumber = "STRIPTILL-0.1";
	id.serialNumber = std::to_string(hal.unitNumber());
	id.manufacturerName = "AgOpen";
	id.hardwareId = "ESP32S3-RCv1.7";
	id.softwareVersion = "0.1.0";
	id.productCode = "STRIPTILL-0.1";
	id.productBrand = "AgOpen";
	id.productModel = "Strip-till";
	return id;
}

agiso::Capabilities App::capabilities() const
{
	agiso::Capabilities can;
	can.virtualTerminal = true;
	can.taskController = true;
	can.rateChannels = CIRCUITS; // the target pressures
	// The pressure control also works on a bench and with a tractor that sends no speed
	can.safeStateWithoutTractorSpeed = false;
	return can;
}

agiso::Geometry App::geometry() const
{
	static constexpr agiso::Connector CONNECTORS[] = { agiso::Connector::ThreePointMounted, agiso::Connector::ThreePointSemiMounted, agiso::Connector::Drawbar, agiso::Connector::BallType };
	agiso::Geometry result;
	result.connector = CONNECTORS[config.geometry.connection & 3];
	result.boomX_mm = -config.geometry.x_mm; // X points forward, the tools are behind
	result.boomY_mm = config.geometry.y_mm;
	result.sections = { { config.width_mm() } };
	result.workSwitch = true; // read_work_switch() knows all the sources
	return result;
}

bool App::read_work_switch()
{
	bool down = true;
	switch (config.geometry.workSource)
	{
		case WorkSwitch:
			down = hal.readDigital(0);
			break;
		case RearHitch:
			down = fresh(tractor.rearHitch) && tractor.hitchInWork;
			break;
		default:
			break;
	}
	return down && speed >= Controller::STANDSTILL_KMH;
}

std::vector<std::string> App::languages() const
{
	return { english ? "en" : "hu" }; // chosen at the start, it does not follow the VT
}

std::string App::translate(const std::string &text, const std::string &) const
{
	return ddop::translate(text, english);
}

agiso::ObjectPool App::object_pool(const std::string &) const
{
	agiso::ObjectPool result;
	result.data = english ? pool::POOL_EN : pool::POOL_HU;
	result.size = english ? sizeof(pool::POOL_EN) : sizeof(pool::POOL_HU);
	std::uint32_t hash = 2166136261U; // the label follows the pool, so a VT never shows an old stored one
	for (std::uint32_t i = 0; i < result.size; i++)
	{
		hash = (hash ^ result.data[i]) * 16777619U;
	}
	char label[8];
	std::snprintf(label, sizeof(label), "S%06X", static_cast<unsigned int>(hash & 0xFFFFFF));
	result.version = label;
	return result;
}

void App::on_address_claimed(std::uint8_t address)
{
	if (address != hal.loadAddress())
	{
		hal.saveAddress(address);
	}
}

void App::enter_safe_state(agiso::SafeReason)
{
	stop_outputs();
}

void App::on_start(agiso::ImplementRuntime &runtimeToUse)
{
	runtime = &runtimeToUse;
	for (std::uint32_t pgn : LISTENED_PGNS)
	{
		CANNetworkManager::CANNetwork.add_any_control_function_parameter_group_number_callback(pgn, on_can_message, this);
	}
}

void App::tick(const agiso::Inputs &in)
{
	{
		const std::lock_guard<std::mutex> lock(receivedMutex);
		tractor = received;
	}
	const std::uint32_t now = hal.millis(); // after the copy, so nothing in it is newer
	speed = in.speed_kmh.value_or(0.0f);

	if ((!in.operating && controller.get_enabled()) || (!in.service && controller.get_test()))
	{
		stop_outputs();
	}
	controller.update(speed);
	if (in.service && !controller.get_test())
	{
		runtime->end_service(); // the output test ended by itself
	}

	if (now - lastSlowTick < SLOW_TICK_MS)
	{
		return;
	}
	lastSlowTick = now;
	find_replaced_vt(now);
	pto = fresh(tractor.rearPto) ? tractor.rearPto.value : (fresh(tractor.frontPto) ? tractor.frontPto.value : 0);
	const float areaPerMinute = speed / 0.06f * config.width_mm() / 1000.0f; // m2/min
	revsPerArea = (speed >= Controller::STANDSTILL_KMH && areaPerMinute > 0) ? pto / areaPerMinute : 0;
	save_settings(now);
	if (geometryEdited && pool::DM_GEO != mask && runtime->geometry_changed()) // refused while the control is on
	{
		geometryEdited = false;
	}
	check_speed(in);
	report_faults();
	if (in.tcConnected)
	{
		report_to_tc();
	}
	if (in.vtConnected)
	{
		show(in);
	}
}

// --- Tractor and VT messages -----------------------------------------------------------------

void App::on_can_message(const CANMessage &message, void *parent)
{
	auto &app = *static_cast<App *>(parent);
	if (message.get_data_length() < 2)
	{
		return;
	}
	const std::lock_guard<std::mutex> lock(app.receivedMutex);
	const std::uint32_t now = app.hal.millis();
	const std::uint16_t raw = message.get_uint16_at(0);
	switch (message.get_identifier().get_parameter_group_number())
	{
		case PGN_VT_TO_ECU:
			if (VT_STATUS == message.get_uint8_at(0))
			{
				const bool ours = message.get_source_control_function() == app.runtime->get_vt()->get_partner_control_function();
				(ours ? app.received.vtStatusTime : app.received.otherVtStatusTime) = now;
			}
			break;
		case PGN_REAR_PTO:
			if (raw < 0xFB00)
				app.received.rearPto = { raw * 0.125f, now, true };
			break;
		case PGN_FRONT_PTO:
			if (raw < 0xFB00)
				app.received.frontPto = { raw * 0.125f, now, true };
			break;
		case PGN_REAR_HITCH:
			if (message.get_uint8_at(0) <= 250)
			{
				app.received.rearHitch = { message.get_uint8_at(0) * 0.4f, now, true };
				app.received.hitchInWork = (1 == (message.get_uint8_at(1) >> 6));
			}
			break;
		default:
			break;
	}
}

// The stack stays with the VT it found first, and only sees that it left when it does not answer two requests
// for address claim. Nobody sends those if one VT is swapped for another, or if the VT restarts with another
// NAME (its number was changed), and then the screens never come back. So ask for the claims ourselves.
void App::find_replaced_vt(std::uint32_t now)
{
	const auto partner = runtime->get_vt()->get_partner_control_function();
	const bool silent = now - tractor.vtStatusTime > VT_SILENT_MS;
	const bool otherVt = 0 != tractor.otherVtStatusTime && now - tractor.otherVtStatusTime < VT_SILENT_MS;
	if (silent && (partner->get_address_valid() || otherVt) && now - claimRequestTime > CLAIM_REQUEST_INTERVAL_MS)
	{
		claimRequestTime = now;
		ParameterGroupNumberRequestProtocol::request_parameter_group_number(static_cast<std::uint32_t>(CANLibParameterGroupNumber::AddressClaim), runtime->get_control_function(), nullptr);
	}
}

bool App::fresh(const BusValue &value) const
{
	return value.seen && hal.millis() - value.time < BUS_TIMEOUT_MS;
}

const char *App::speed_source(agiso::SpeedSource source) const
{
	switch (source)
	{
		case agiso::SpeedSource::MachineSelected:
			return english ? "SELECTED" : "G\xC9P";
		case agiso::SpeedSource::Ground:
			return "RADAR/GPS";
		case agiso::SpeedSource::Wheel:
			return english ? "WHEEL" : "KER\xC9K";
		default:
			return english ? "NONE" : "NINCS"; // the others are not in the speed_order() of the base
	}
}

// --- Settings --------------------------------------------------------------------------------

std::map<std::uint16_t, App::Setting> App::page_settings()
{
	auto &a = config.analog[calChannel];
	auto &c = config.circuit[outCircuit];
	auto &g = config.geometry;
	return {
		{ pool::IN_TARGET1, { &config.circuit[0].target, 0 } },
		{ pool::IN_TARGET2, { &config.circuit[1].target, 0 } },
		{ pool::IN_TARGET3, { &config.circuit[2].target, 0 } },
		{ pool::IN_CAL_OFFSET, { &a.offset_mV, 0 } },
		{ pool::IN_CAL_DIV, { &a.divisor, 0 } },
		{ pool::IN_CAL_FINE, { &a.fine, 0 } },
		{ pool::IN_CAL_LOW_EN, { &a.lowEnabled, 0 } },
		{ pool::IN_CAL_LOW, { &a.low, 0 } },
		{ pool::IN_CAL_HIGH_EN, { &a.highEnabled, 0 } },
		{ pool::IN_CAL_HIGH, { &a.high, 0 } },
		{ pool::IN_CAL_DELAY, { &a.delay, 0 } },
		{ pool::IN_MODE, { &c.mode, 0 } },
		{ pool::IN_CHANNEL, { &c.channel, 0 } },
		{ pool::IN_SENSOR, { &c.sensor, 0 } },
		{ pool::IN_KP, { &c.kp, 0 } },
		{ pool::IN_KI, { &c.ki, 0 } },
		{ pool::IN_DB, { &c.deadband, 0 } },
		{ pool::IN_PMIN, { &c.minPwm, 0 } },
		{ pool::IN_PMAX, { &c.maxPwm, 0 } },
		{ pool::IN_PULSE, { &c.pulse, 0 } },
		{ pool::IN_WAIT, { &c.wait, 0 } },
		{ pool::IN_ROWS, { &g.rows, 0 } },
		{ pool::IN_SPACING, { &g.spacing_mm, 0 } },
		{ pool::IN_CONN, { &g.connection, 0 } },
		{ pool::IN_GEO_X, { &g.x_mm, 0 } },
		{ pool::IN_GEO_Y, { &g.y_mm, Y_OFFSET } },
		{ pool::IN_WORKSRC, { &g.workSource, 0 } },
	};
}

void App::settings_changed()
{
	saveNeeded = true;
	saveTime = hal.millis();
}

void App::save_settings(std::uint32_t now)
{
	if (saveNeeded && now - saveTime >= SAVE_DELAY_MS)
	{
		hal.save(config);
		saveNeeded = false;
	}
}

// --- The driver ------------------------------------------------------------------------------

void App::on_vt_connected()
{
	sentNumbers.clear();
	sentTexts.clear();
	sentFills.clear();
	alarmShown = 0;
	show_mask(pool::DM_MAIN);
}

void App::on_vt_event(const agiso::VtEvent &event)
{
	using Action = agiso::VtEvent::Action;
	if (agiso::VtEvent::Type::Number != event.type)
	{
		// The VT repeats "still held", so holding a button on the screen keeps changing the value
		if (Action::ButtonPressedOrLatched == event.action || (agiso::VtEvent::Type::Button == event.type && Action::ButtonStillHeld == event.action))
		{
			handle_key(event.key);
		}
		return;
	}
	sentNumbers[event.objectId] = static_cast<std::int32_t>(event.value); // the VT shows it already
	for (int i = 0; i < OUTPUTS; i++)
	{
		static constexpr std::uint16_t STEP = pool::IN_TEST2 - pool::IN_TEST1;
		if (event.objectId == pool::IN_TEST1 + i * STEP)
		{
			controller.set_test_output(i + 1, (static_cast<std::int32_t>(event.value) - 100) / 100.0f);
			return;
		}
	}
	const auto settings = page_settings();
	const auto setting = settings.find(event.objectId);
	if (settings.end() != setting)
	{
		*setting->second.value = static_cast<std::int32_t>(event.value) - setting->second.offset;
		geometryEdited |= (pool::DM_GEO == mask);
		settings_changed();
	}
}

void App::stop_outputs()
{
	controller.set_test(false, speed);
	controller.set_enabled(false);
}

void App::switch_control()
{
	if (controller.get_enabled())
	{
		runtime->request_operation(false);
		stop_outputs();
	}
	else if (!controller.get_test() && runtime->request_operation(true))
	{
		controller.set_enabled(true);
	}
}

void App::switch_test()
{
	if (controller.get_test())
	{
		runtime->end_service();
		stop_outputs();
	}
	else if (speed < Controller::STANDSTILL_KMH && runtime->begin_service(agiso::Service::WhileScreenShown))
	{
		controller.set_test(true, speed);
	}
}

void App::step_page(int step)
{
	if (pool::DM_CAL == mask)
	{
		calChannel = (calChannel + step + ANALOGS) % ANALOGS;
	}
	else
	{
		outCircuit = (outCircuit + step + CIRCUITS) % CIRCUITS;
	}
}

void App::handle_key(std::uint8_t code)
{
	if (code >= pool::BTN_MINUS1_CODE && code < pool::BTN_MINUS1_CODE + 2 * CIRCUITS)
	{
		const int button = code - pool::BTN_MINUS1_CODE; // minus 1, plus 1, minus 2, ...
		step_target(config, button / 2, (button % 2) ? 1 : -1);
		settings_changed();
		return;
	}
	switch (code)
	{
		case pool::KEY_ONOFF_CODE:
			switch_control();
			break;
		case pool::KEY_CAL_CODE:
			show_mask(pool::DM_CAL);
			break;
		case pool::KEY_OUT_CODE:
			show_mask(pool::DM_OUT);
			break;
		case pool::KEY_TEST_CODE:
			show_mask(pool::DM_TEST);
			break;
		case pool::KEY_BUS_CODE:
			show_mask(pool::DM_BUS);
			break;
		case pool::KEY_GEO_CODE:
			show_mask(pool::DM_GEO);
			break;
		case pool::KEY_HOME_CODE:
			if (controller.get_test())
			{
				switch_test();
			}
			show_mask(pool::DM_MAIN);
			break;
		case pool::KEY_PREV_CODE:
			step_page(-1);
			break;
		case pool::KEY_NEXT_CODE:
			step_page(1);
			break;
		case pool::KEY_ZERO_CODE:
			if (controller.analogValid[calChannel])
			{
				config.analog[calChannel].offset_mV = not_negative(round_to_int(controller.milliVolts[calChannel]));
				settings_changed();
			}
			break;
		case pool::KEY_TEST_ONOFF_CODE:
			switch_test();
			break;
		case pool::KEY_ALL_OFF_CODE:
			for (int i = 1; i <= OUTPUTS; i++)
			{
				controller.set_test_output(i, 0);
			}
			break;
		case pool::KEY_DDOP_CODE:
			geometryEdited = !runtime->geometry_changed(); // if refused, tick() tries again
			break;
		case pool::KEY_ACK_CODE:
			if (pool::AM_SPEED == alarmShown)
			{
				speedLossAcknowledged = true;
				break;
			}
			for (int i = 0; i < ANALOGS; i++)
			{
				if (Fault::None != controller.fault[i])
				{
					acknowledged |= (1U << i);
				}
			}
			break;
		default:
			break;
	}
}

// --- Screens ---------------------------------------------------------------------------------

void App::show_mask(std::uint16_t newMask)
{
	mask = newMask;
	if (0 == alarmShown)
	{
		runtime->get_vt()->send_change_active_mask(0, mask);
	}
}

void App::number(std::uint16_t id, std::int32_t value)
{
	const auto sent = sentNumbers.find(id);
	if (sendBudget > 0 && (sentNumbers.end() == sent || sent->second != value) &&
	    runtime->get_vt()->send_change_numeric_value(id, static_cast<std::uint32_t>(value)))
	{
		sentNumbers[id] = value;
		sendBudget--;
	}
}

void App::text(std::uint16_t id, std::string value, std::size_t length)
{
	value.resize(length, ' '); // an output string never grows, so clear the rest
	const auto sent = sentTexts.find(id);
	if (sendBudget > 0 && (sentTexts.end() == sent || sent->second != value) && runtime->get_vt()->send_change_string_value(id, value))
	{
		sentTexts[id] = value;
		sendBudget--;
	}
}

void App::fill(std::uint16_t id, std::uint16_t fillObject)
{
	std::uint8_t attribute = 7; // of an ellipse
	if (pool::OBJ_STATUS == id || pool::OBJ_TEST == id)
	{
		attribute = 5; // of a rectangle
	}
	else if (pool::CYL1 == id || pool::CYL2 == id || pool::CYL3 == id)
	{
		attribute = 4; // of a polygon
	}
	const auto sent = sentFills.find(id);
	if (sendBudget > 0 && (sentFills.end() == sent || sent->second != fillObject) &&
	    runtime->get_vt()->send_change_attribute(id, attribute, static_cast<std::uint32_t>(fillObject)))
	{
		sentFills[id] = fillObject;
		sendBudget--;
	}
}

void App::led(std::uint16_t id, bool on)
{
	fill(id, on ? pool::FILL_GREEN : pool::FILL_GREY);
}

void App::show_state(std::uint16_t box, std::uint16_t string, bool on, const char *onText, std::uint16_t onFill)
{
	const bool stopButton = runtime->get_reason_active(agiso::SafeReason::StopAll);
	fill(box, stopButton ? pool::FILL_RED : (on ? onFill : pool::FILL_GREY));
	text(string, stopButton ? "   STOP" : (on ? onText : (english ? "   OFF" : "    KI")), 10);
}

// The first fault the driver has not seen yet, -1: none
int App::fault_to_show()
{
	int result = -1;
	for (int i = 0; i < ANALOGS; i++)
	{
		if (Fault::None == controller.fault[i])
		{
			acknowledged &= ~(1U << i);
		}
		else if (result < 0 && 0 == (acknowledged & (1U << i)))
		{
			result = i;
		}
	}
	return result;
}

void App::show_fault(int input)
{
	const auto &analog = config.analog[input];
	std::string name = (SUPPLY_ANALOG == input) ? (english ? "Supply" : "Bet\xE1p") : "";
	static const char *const NAMES[2][CIRCUITS] = { { "Kocsi", "S\xE1vtiszt\xEDt\xF3", "Lez\xE1r\xF3" }, { "Carriage", "Row cleaner", "Closer" } };
	for (int i = 0; i < CIRCUITS; i++)
	{
		if (config.circuit[i].sensor == input)
		{
			name = NAMES[english][i];
		}
	}
	char line[40];
	switch (controller.fault[input])
	{
		case Fault::Sensor:
			std::snprintf(line, sizeof(line), "%s", english ? "No sensor signal" : "Nincs szenzorjel");
			break;
		case Fault::Low:
			std::snprintf(line, sizeof(line), "%.1f bar < %.1f bar", controller.bar[input], analog.low / 10.0);
			break;
		default:
			std::snprintf(line, sizeof(line), "%.1f bar > %.1f bar", controller.bar[input], analog.high / 10.0);
			break;
	}
	text(pool::STR_ALARM1, "AIN" + std::to_string(input) + "  " + name, 26);
	if (pool::AM_FAULT != alarmShown || 0 == hal.millis() / 1000 % 2)
	{
		text(pool::STR_ALARM2, line, 26);
	}
}

// The base already waited over 1 s for a missing message, so this does not flicker
void App::check_speed(const agiso::Inputs &in)
{
	speedSeen |= in.speed_kmh.has_value();
	speedLost = speedSeen && !in.speed_kmh.has_value() && controller.get_enabled();
	speedLossAcknowledged &= speedLost; // a new loss is a new alarm
}

void App::update_alarm()
{
	const int input = fault_to_show();
	std::uint16_t alarm = 0;
	if (input >= 0)
	{
		show_fault(input);
		alarm = pool::AM_FAULT;
	}
	else if (speedLost && !speedLossAcknowledged)
	{
		alarm = pool::AM_SPEED;
	}
	if (alarm != alarmShown && runtime->get_vt()->send_change_active_mask(0, (0 != alarm) ? alarm : mask))
	{
		alarmShown = alarm;
	}
}

void App::show(const agiso::Inputs &in)
{
	sendBudget = 25;
	update_alarm();
	for (const auto &setting : page_settings())
	{
		number(setting.first, *setting.second.value + setting.second.offset);
	}
	switch (mask)
	{
		case pool::DM_MAIN:
			show_main(in);
			break;
		case pool::DM_CAL:
			show_calibration();
			break;
		case pool::DM_OUT:
		{
			static const char *const NAMES[2][CIRCUITS] = { { "1 Kocsi", "2 S\xE1vtiszt\xEDt\xF3", "3 Lez\xE1r\xF3" }, { "1 Carriage", "2 Row cleaner", "3 Closer" } };
			text(pool::STR_OUT_CH, NAMES[english][outCircuit], 13);
			break;
		}
		case pool::DM_TEST:
			show_test();
			break;
		case pool::DM_BUS:
			show_bus(in);
			break;
		case pool::DM_GEO:
			number(pool::OUT_WIDTH, config.width_mm());
			break;
		default:
			break;
	}
}

void App::show_main(const agiso::Inputs &in)
{
	const bool fault = std::any_of(controller.fault, controller.fault + ANALOGS, [](Fault f) { return Fault::None != f; });
	if (fault)
	{
		show_state(pool::OBJ_STATUS, pool::STR_STATUS, true, english ? "  FAULT" : "   HIBA", pool::FILL_RED);
	}
	else
	{
		show_state(pool::OBJ_STATUS, pool::STR_STATUS, controller.get_enabled(), english ? "    ON" : "    BE", pool::FILL_GREEN);
	}
	static constexpr std::uint16_t LEDS[] = { pool::LED_C1, pool::LED_C2, pool::LED_C3 };
	static constexpr std::uint16_t CYLINDERS[] = { pool::CYL1, pool::CYL2, pool::CYL3 };
	static constexpr std::uint16_t ACTUAL[] = { pool::OUT_ACTUAL1, pool::OUT_ACTUAL2, pool::OUT_ACTUAL3 };
	static constexpr std::uint16_t DUTY[] = { pool::OUT_DUTY1, pool::OUT_DUTY2, pool::OUT_DUTY3 };
	for (int i = 0; i < CIRCUITS; i++)
	{
		const auto &circuit = config.circuit[i];
		const int sensor = sensor_of(circuit);
		const float actual = controller.bar[sensor];
		const bool good = std::fabs(actual - circuit.target / 10.0f) <= circuit.deadband / 10.0f * 1.5f;
		const std::uint16_t state = Fault::None != controller.fault[sensor] ? pool::FILL_RED : (!controller.get_enabled() ? pool::FILL_GREY : (good ? pool::FILL_GREEN : pool::FILL_ORANGE));
		fill(LEDS[i], state);
		fill(CYLINDERS[i], state);
		number(ACTUAL[i], not_negative(config.analog[sensor].fine ? round_to_int(actual * 10) : round_to_int(actual) * 10));
		number(DUTY[i], round_to_int(controller.duty[i] * 100) + 100);
	}
	number(pool::OUT_SUPPLY, not_negative(round_to_int(controller.bar[SUPPLY_ANALOG] * 10)));
	number(pool::OUT_SPEED, round_to_int(speed * 10));
	number(pool::OUT_PTO, round_to_int(pto));
	number(pool::OUT_REVS, round_to_int(revsPerArea * 100));
	number(pool::OUT_AREA, round_to_int(runtime->get_area() / 100));
	text(pool::STR_WORK, in.sections[0] ? (english ? "YES" : "IGEN") : (english ? "NO" : "NEM"), 4);
}

void App::show_calibration()
{
	text(pool::STR_CAL_CH, "AIN" + std::to_string(calChannel) + (SUPPLY_ANALOG == calChannel ? (english ? " SUP" : " T\xC1P") : ""), 10);
	number(pool::OUT_CAL_RAW, not_negative(round_to_int(controller.milliVolts[calChannel])));
	const float value = controller.bar[calChannel];
	number(pool::OUT_CAL_VALUE, (config.analog[calChannel].fine ? round_to_int(value * 10) : round_to_int(value) * 10) + PRESSURE_OFFSET);
}

void App::show_test()
{
	show_state(pool::OBJ_TEST, pool::STR_TEST, controller.get_test(), english ? "   TEST" : "  TESZT", pool::FILL_ORANGE);
	for (int i = 0; i < OUTPUTS; i++)
	{
		static constexpr std::uint16_t STEP = pool::IN_TEST2 - pool::IN_TEST1;
		const float duty = controller.get_test_output(i + 1);
		number(pool::IN_TEST1 + i * STEP, round_to_int(duty * 100) + 100);
		led(pool::LED_T1 + i * STEP, controller.get_test() && 0 != duty);
	}
	static constexpr std::uint16_t RAW[] = { pool::OUT_RAW0, pool::OUT_RAW1, pool::OUT_RAW2, pool::OUT_RAW3 };
	for (int i = 0; i < ANALOGS; i++)
	{
		number(RAW[i], not_negative(round_to_int(controller.milliVolts[i])));
	}
	led(pool::LED_D1, hal.readDigital(0));
	led(pool::LED_D2, hal.readDigital(1));
	led(pool::LED_D3, hal.readDigital(2));
	number(pool::OUT_FLOW1, round_to_int(hal.readFlowHz(0) * 10));
	number(pool::OUT_FLOW2, round_to_int(hal.readFlowHz(1) * 10));
}

void App::show_bus(const agiso::Inputs &in)
{
	auto show = [&](std::uint16_t ledId, std::uint16_t id, const BusValue &value, float scale) {
		led(ledId, fresh(value));
		number(id, fresh(value) ? round_to_int(value.value * scale) : 0);
	};
	auto show_speed = [&](std::uint16_t ledId, std::uint16_t id, const std::optional<agiso::Speed> &value) {
		led(ledId, value.has_value());
		number(id, value.has_value() ? round_to_int(value->kmh * 10) : 0);
	};
	show_speed(pool::LED_GSPEED, pool::OUT_GSPEED, in.speeds.ground);
	show_speed(pool::LED_WSPEED, pool::OUT_WSPEED, in.speeds.wheel);
	show_speed(pool::LED_MSPEED, pool::OUT_MSPEED, in.speeds.machineSelected);
	show(pool::LED_RPTO, pool::OUT_RPTO, tractor.rearPto, 1);
	show(pool::LED_FPTO, pool::OUT_FPTO, tractor.frontPto, 1);
	show(pool::LED_RHITCH, pool::OUT_RHITCH, tractor.rearHitch, 10);
	text(pool::STR_SPEED_SRC, speed_source(in.speedSource), 10);
	text(pool::STR_TC, in.tcConnected ? "OK" : (english ? "NONE" : "NINCS"), 10);
	number(pool::OUT_REVS2, round_to_int(revsPerArea * 100));
}

// --- Diagnostics and Task Controller ---------------------------------------------------------

void App::report_faults()
{
	for (int i = 0; i < ANALOGS; i++)
	{
		const Fault fault = controller.fault[i];
		if (fault == reported[i])
		{
			continue;
		}
		if (Fault::None != reported[i])
		{
			runtime->set_fault(trouble_code(i, reported[i]), false);
		}
		if (Fault::None != fault)
		{
			runtime->set_fault(trouble_code(i, fault), true);
		}
		reported[i] = fault;
	}
}

void App::report_to_tc()
{
	int index = 0;
	auto report = [&](std::uint16_t element, DataDescriptionIndex dataIndex, std::int32_t step) {
		std::int32_t value = 0;
		tc_read(element, ddi(dataIndex), value);
		if (std::abs(value - lastTc[index]) >= step)
		{
			lastTc[index] = value;
			runtime->tc_value_changed(element, ddi(dataIndex));
		}
		index++;
	};
	report(agiso::ddop::BOOM_ELEMENT, DataDescriptionIndex::ActualRevolutionsPerTime, 100000); // 10 rpm
	report(agiso::ddop::BOOM_ELEMENT, DataDescriptionIndex::ActualCountPerAreaApplicationRate, 50);
	for (int i = 0; i < CIRCUITS; i++)
	{
		report(ddop::CIRCUIT_1 + i, DataDescriptionIndex::SetpointDownforcePressure, 1);
		report(ddop::CIRCUIT_1 + i, DataDescriptionIndex::ActualDownforcePressure, PASCAL_PER_BAR);
	}
}

bool App::extend_ddop(DeviceDescriptorObjectPool &pool, const std::string &) const
{
	return ddop::extend(pool, english);
}

bool App::tc_read(std::uint16_t element, std::uint16_t dataIndex, std::int32_t &value)
{
	if (element >= ddop::CIRCUIT_1 && element < ddop::CIRCUIT_1 + CIRCUITS)
	{
		const auto &circuit = config.circuit[element - ddop::CIRCUIT_1];
		if (ddi(DataDescriptionIndex::SetpointDownforcePressure) == dataIndex)
		{
			value = circuit.target * (PASCAL_PER_BAR / 10);
			return true;
		}
		if (ddi(DataDescriptionIndex::ActualDownforcePressure) == dataIndex)
		{
			value = round_to_int(controller.bar[sensor_of(circuit)] * PASCAL_PER_BAR);
			return true;
		}
	}
	else if (agiso::ddop::BOOM_ELEMENT == element)
	{
		if (ddi(DataDescriptionIndex::ActualRevolutionsPerTime) == dataIndex)
		{
			value = round_to_int(pto * 10000.0);
			return true;
		}
		if (ddi(DataDescriptionIndex::ActualCountPerAreaApplicationRate) == dataIndex)
		{
			value = round_to_int(revsPerArea * 1000.0);
			return true;
		}
	}
	return false;
}

bool App::tc_write(std::uint16_t element, std::uint16_t dataIndex, std::int32_t value)
{
	if (element >= ddop::CIRCUIT_1 && element < ddop::CIRCUIT_1 + CIRCUITS && ddi(DataDescriptionIndex::SetpointDownforcePressure) == dataIndex)
	{
		// A prescription map sets the target. It is not saved to the flash.
		config.circuit[element - ddop::CIRCUIT_1].target = not_negative(std::min<std::int32_t>(value / (PASCAL_PER_BAR / 10), MAX_TARGET));
		return true;
	}
	return false;
}
