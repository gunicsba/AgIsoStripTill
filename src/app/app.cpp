#include "app.hpp"
#include "ddop.hpp"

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
	constexpr std::uint32_t BUS_TIMEOUT_MS = 1500;
	constexpr std::uint32_t SAVE_DELAY_MS = 2000;
	constexpr std::uint32_t PGN_VT_TO_ECU = static_cast<std::uint32_t>(CANLibParameterGroupNumber::VirtualTerminalToECU);
	constexpr std::uint8_t VT_STATUS = 0xFE;
	constexpr std::uint32_t VT_SILENT_MS = 4000; // the status comes every second
	constexpr std::uint32_t CLAIM_REQUEST_INTERVAL_MS = 3000;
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
}

App::App(Hal &halToUse, bool useEnglish) :
  controller(halToUse, config), hal(halToUse), english(useEnglish)
{
	hal.load(config);
}

App::~App()
{
	if (vt)
	{
		vt->terminate();
	}
	if (tc)
	{
		tc->terminate();
	}
	if (diagnostics)
	{
		diagnostics->terminate();
	}
	controller.all_off();
}

void App::start()
{
	NAME name(0);
	name.set_arbitrary_address_capable(true);
	name.set_industry_group(2);
	name.set_device_class(2); // tillage
	name.set_function_code(static_cast<std::uint8_t>(NAME::Function::RateControl));
	name.set_identity_number(75);
	name.set_manufacturer_code(1407); // the AgIsoStack++ examples' code: for the bench, not for sale

	ecu = CANNetworkManager::CANNetwork.create_internal_control_function(name, 0);
	const std::vector<NAMEFilter> vtFilter = { NAMEFilter(NAME::NAMEParameters::FunctionCode, static_cast<std::uint8_t>(NAME::Function::VirtualTerminal)) };
	const std::vector<NAMEFilter> tcFilter = { NAMEFilter(NAME::NAMEParameters::FunctionCode, static_cast<std::uint8_t>(NAME::Function::TaskController)),
		                                         NAMEFilter(NAME::NAMEParameters::FunctionInstance, 0) };
	auto vtPartner = CANNetworkManager::CANNetwork.create_partnered_control_function(0, vtFilter);
	auto tcPartner = CANNetworkManager::CANNetwork.create_partnered_control_function(0, tcFilter);

	diagnostics.reset(new DiagnosticProtocol(ecu));
	diagnostics->initialize();
	diagnostics->set_product_identification_code("STRIPTILL-0.1");
	diagnostics->set_product_identification_brand("AgOpen");
	diagnostics->set_product_identification_model("Strip-till");
	diagnostics->set_software_id_field(0, "0.1.0");
	using Functions = ControlFunctionFunctionalities::Functionalities;
	auto &functionalities = diagnostics->ControlFunctionFunctionalitiesMessageInterface;
	functionalities.set_functionality_is_supported(Functions::MinimumControlFunction, 1, true);
	functionalities.set_functionality_is_supported(Functions::UniversalTerminalWorkingSet, 1, true);
	functionalities.set_functionality_is_supported(Functions::TaskControllerBasicClient, 1, true);

	speedMessages.reset(new SpeedMessagesInterface(nullptr)); // listen only
	speedMessages->initialize();
	speedMessages->get_ground_based_machine_speed_data_event_publisher().add_listener([this](const std::shared_ptr<GroundBasedSpeedData> &data, bool) {
		const std::lock_guard<std::recursive_mutex> lock(mutex);
		tractor.ground = { data->get_machine_speed() * 0.0036f, hal.millis(), true };
	});
	speedMessages->get_wheel_based_machine_speed_data_event_publisher().add_listener([this](const std::shared_ptr<WheelBasedMachineSpeedData> &data, bool) {
		const std::lock_guard<std::recursive_mutex> lock(mutex);
		tractor.wheel = { data->get_machine_speed() * 0.0036f, hal.millis(), true };
	});
	speedMessages->get_machine_selected_speed_data_event_publisher().add_listener([this](const std::shared_ptr<MachineSelectedSpeedData> &data, bool) {
		const std::lock_guard<std::recursive_mutex> lock(mutex);
		tractor.machine = { data->get_machine_speed() * 0.0036f, hal.millis(), true };
	});
	vt = std::make_shared<VirtualTerminalClient>(vtPartner, ecu); // on_can_message() uses it
	for (std::uint32_t pgn : { PGN_REAR_PTO, PGN_FRONT_PTO, PGN_REAR_HITCH, PGN_VT_TO_ECU })
	{
		CANNetworkManager::CANNetwork.add_any_control_function_parameter_group_number_callback(pgn, on_can_message, this);
	}

	const std::uint8_t *data = english ? pool::POOL_EN : pool::POOL_HU;
	const std::uint32_t size = english ? sizeof(pool::POOL_EN) : sizeof(pool::POOL_HU);
	std::uint32_t hash = 2166136261U; // the label follows the pool, so a VT never shows an old stored one
	for (std::uint32_t i = 0; i < size; i++)
	{
		hash = (hash ^ data[i]) * 16777619U;
	}
	char label[8];
	std::snprintf(label, sizeof(label), "S%06X", static_cast<unsigned int>(hash & 0xFFFFFF));
	vt->set_object_pool(0, data, size, label);
	vt->set_object_pool_scaling(0, 480, 60);
	auto onKey = [this](const VirtualTerminalClient::VTKeyEvent &event) {
		if (VirtualTerminalClient::KeyActivationCode::ButtonPressedOrLatched == event.keyEvent)
		{
			const std::lock_guard<std::recursive_mutex> lock(mutex);
			events.push_back({ true, event.objectID, event.keyNumber });
		}
	};
	vt->get_vt_soft_key_event_dispatcher().add_listener(onKey);
	vt->get_vt_button_event_dispatcher().add_listener([this](const VirtualTerminalClient::VTKeyEvent &event) {
		// The VT repeats "still held", so holding a button keeps changing the value
		if (VirtualTerminalClient::KeyActivationCode::ButtonPressedOrLatched == event.keyEvent ||
		    VirtualTerminalClient::KeyActivationCode::ButtonStillHeld == event.keyEvent)
		{
			const std::lock_guard<std::recursive_mutex> lock(mutex);
			events.push_back({ true, event.objectID, event.keyNumber });
		}
	});
	vt->get_vt_change_numeric_value_event_dispatcher().add_listener([this](const VirtualTerminalClient::VTChangeNumericValueEvent &event) {
		const std::lock_guard<std::recursive_mutex> lock(mutex);
		events.push_back({ false, event.objectID, event.value });
	});
	vt->initialize(true);

	tc = std::make_shared<TaskControllerClient>(tcPartner, ecu, vtPartner);
	tc->add_request_value_callback(on_tc_request, this);
	tc->add_value_command_callback(on_tc_command, this);
	if (auto description = ddop::build(config, ecu->get_NAME(), english))
	{
		tc->configure(description, 1, 0, CIRCUITS, true, false, true, false, false);
		tc->initialize(true);
	}
	else
	{
		std::puts("The device description is faulty, no Task Controller");
	}
}

void App::on_can_message(const CANMessage &message, void *parent)
{
	auto &app = *static_cast<App *>(parent);
	if (message.get_data_length() < 2)
	{
		return;
	}
	const std::lock_guard<std::recursive_mutex> lock(app.mutex);
	const std::uint32_t now = app.hal.millis();
	const std::uint16_t raw = message.get_uint16_at(0);
	switch (message.get_identifier().get_parameter_group_number())
	{
		case PGN_VT_TO_ECU:
			if (VT_STATUS == message.get_uint8_at(0))
			{
				const bool ours = message.get_source_control_function() == app.vt->get_partner_control_function();
				(ours ? app.vtStatusTime : app.otherVtStatusTime) = now;
			}
			break;
		case PGN_REAR_PTO:
			if (raw < 0xFB00)
				app.tractor.rearPto = { raw * 0.125f, now, true };
			break;
		case PGN_FRONT_PTO:
			if (raw < 0xFB00)
				app.tractor.frontPto = { raw * 0.125f, now, true };
			break;
		case PGN_REAR_HITCH:
			if (message.get_uint8_at(0) <= 250)
			{
				app.tractor.rearHitch = { message.get_uint8_at(0) * 0.4f, now, true };
				app.tractor.hitchInWork = (1 == (message.get_uint8_at(1) >> 6));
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
	const auto partner = vt->get_partner_control_function();
	const bool silent = now - vtStatusTime > VT_SILENT_MS;
	const bool otherVt = 0 != otherVtStatusTime && now - otherVtStatusTime < VT_SILENT_MS;
	if (silent && (partner->get_address_valid() || otherVt) && now - claimRequestTime > CLAIM_REQUEST_INTERVAL_MS)
	{
		claimRequestTime = now;
		ParameterGroupNumberRequestProtocol::request_parameter_group_number(static_cast<std::uint32_t>(CANLibParameterGroupNumber::AddressClaim), ecu, nullptr);
	}
}

bool App::fresh(const BusValue &value) const
{
	return value.seen && hal.millis() - value.time < BUS_TIMEOUT_MS;
}

void App::read_speed(const char *&source)
{
	source = english ? "NONE" : "NINCS";
	speed = 0;
	for (const auto &candidate : { std::make_pair(&tractor.machine, english ? "SELECTED" : "G\xC9P"),
	                               std::make_pair(&tractor.ground, "RADAR/GPS"),
	                               std::make_pair(&tractor.wheel, english ? "WHEEL" : "KER\xC9K") })
	{
		if (fresh(*candidate.first))
		{
			speed = candidate.first->value;
			source = candidate.second;
			return;
		}
	}
}

void App::control()
{
	const std::lock_guard<std::recursive_mutex> lock(mutex);
	controller.update(speed);
}

// --- Settings ------------------------------------------------------------------------------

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

void App::handle(const Event &event)
{
	if (event.isKey)
	{
		handle_key(static_cast<std::uint8_t>(event.value));
		return;
	}
	sentNumbers[event.id] = static_cast<std::int32_t>(event.value); // the VT shows it already
	if (event.id >= pool::IN_TEST1 && event.id <= pool::LED_T10)
	{
		for (int i = 0; i < OUTPUTS; i++)
		{
			static constexpr std::uint16_t STEP = pool::IN_TEST2 - pool::IN_TEST1;
			if (event.id == pool::IN_TEST1 + i * STEP)
			{
				controller.set_test_output(i + 1, (static_cast<std::int32_t>(event.value) - 100) / 100.0f);
			}
		}
		return;
	}
	const auto settings = page_settings();
	const auto setting = settings.find(event.id);
	if (settings.end() != setting)
	{
		*setting->second.value = static_cast<std::int32_t>(event.value) - setting->second.offset;
		saveNeeded = true;
		saveTime = hal.millis();
	}
}

void App::leave_test()
{
	if (controller.get_test())
	{
		controller.set_test(false, speed);
	}
}

void App::handle_key(std::uint8_t code)
{
	if (code >= pool::BTN_MINUS1_CODE && code < pool::BTN_MINUS1_CODE + 2 * CIRCUITS)
	{
		const int button = code - pool::BTN_MINUS1_CODE; // minus 1, plus 1, minus 2, ...
		step_target(config, button / 2, (button % 2) ? 1 : -1);
		saveNeeded = true;
		saveTime = hal.millis();
		return;
	}
	switch (code)
	{
		case pool::KEY_ONOFF_CODE:
			controller.set_enabled(!controller.get_enabled());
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
			leave_test();
			show_mask(pool::DM_MAIN);
			break;
		case pool::KEY_PREV_CODE:
		case pool::KEY_NEXT_CODE:
		{
			const int step = (pool::KEY_NEXT_CODE == code) ? 1 : -1;
			if (pool::DM_CAL == mask)
			{
				calChannel = (calChannel + step + ANALOGS) % ANALOGS;
			}
			else
			{
				outCircuit = (outCircuit + step + CIRCUITS) % CIRCUITS;
			}
			break;
		}
		case pool::KEY_ZERO_CODE:
			if (controller.analogValid[calChannel])
			{
				config.analog[calChannel].offset_mV = not_negative(round_to_int(controller.milliVolts[calChannel]));
				saveNeeded = true;
				saveTime = hal.millis();
			}
			break;
		case pool::KEY_TEST_ONOFF_CODE:
			controller.set_test(!controller.get_test(), speed);
			break;
		case pool::KEY_ALL_OFF_CODE:
			for (int i = 1; i <= OUTPUTS; i++)
			{
				controller.set_test_output(i, 0);
			}
			break;
		case pool::KEY_DDOP_CODE:
			if (auto description = ddop::build(config, ecu->get_NAME(), english))
			{
				tc->reupload_device_descriptor_object_pool(description);
			}
			break;
		case pool::KEY_ACK_CODE:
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

// --- Screens -------------------------------------------------------------------------------

void App::show_mask(std::uint16_t newMask)
{
	mask = newMask;
	if (!alarmShown)
	{
		vt->send_change_active_mask(0, mask);
	}
}

void App::number(std::uint16_t id, std::int32_t value, bool force)
{
	const auto sent = sentNumbers.find(id);
	if ((sendBudget > 0 || force) && (sentNumbers.end() == sent || sent->second != value) &&
	    vt->send_change_numeric_value(id, static_cast<std::uint32_t>(value)))
	{
		sentNumbers[id] = value;
		sendBudget--;
	}
}

void App::text(std::uint16_t id, std::string value, std::size_t length)
{
	value.resize(length, ' '); // an output string never grows, so clear the rest
	const auto sent = sentTexts.find(id);
	if (sendBudget > 0 && (sentTexts.end() == sent || sent->second != value) && vt->send_change_string_value(id, value))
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
	    vt->send_change_attribute(id, attribute, static_cast<std::uint32_t>(fillObject)))
	{
		sentFills[id] = fillObject;
		sendBudget--;
	}
}

void App::update_alarm()
{
	int shown = -1;
	for (int i = 0; i < ANALOGS; i++)
	{
		if (Fault::None == controller.fault[i])
		{
			acknowledged &= ~(1U << i);
			continue;
		}
		if (shown < 0 && 0 == (acknowledged & (1U << i)))
		{
			shown = i;
		}
	}
	if (shown >= 0)
	{
		const auto &analog = config.analog[shown];
		std::string name = (SUPPLY_ANALOG == shown) ? (english ? "Supply" : "Bet\xE1p") : "";
		static const char *const NAMES[2][CIRCUITS] = { { "Kocsi", "S\xE1vtiszt\xEDt\xF3", "Lez\xE1r\xF3" }, { "Carriage", "Row cleaner", "Closer" } };
		for (int i = 0; i < CIRCUITS; i++)
		{
			if (config.circuit[i].sensor == shown)
			{
				name = NAMES[english][i];
			}
		}
		char line[40];
		switch (controller.fault[shown])
		{
			case Fault::Sensor:
				std::snprintf(line, sizeof(line), "%s", english ? "No sensor signal" : "Nincs szenzorjel");
				break;
			case Fault::Low:
				std::snprintf(line, sizeof(line), "%.1f bar < %.1f bar", controller.bar[shown], analog.low / 10.0);
				break;
			default:
				std::snprintf(line, sizeof(line), "%.1f bar > %.1f bar", controller.bar[shown], analog.high / 10.0);
				break;
		}
		text(pool::STR_ALARM1, "AIN" + std::to_string(shown) + "  " + name, 26);
		if (!alarmShown || 0 == hal.millis() / 1000 % 2)
		{
			text(pool::STR_ALARM2, line, 26);
		}
	}
	const bool show = shown >= 0;
	if (show != alarmShown && vt->send_change_active_mask(0, show ? pool::AM_FAULT : mask))
	{
		alarmShown = show;
	}
}

void App::update()
{
	const std::lock_guard<std::recursive_mutex> lock(mutex);
	const std::uint32_t now = hal.millis();
	find_replaced_vt(now);

	const char *speedSource;
	read_speed(speedSource);
	pto = fresh(tractor.rearPto) ? tractor.rearPto.value : (fresh(tractor.frontPto) ? tractor.frontPto.value : 0);
	switch (config.geometry.workSource)
	{
		case WorkSwitch:
			working = hal.readDigital(0);
			break;
		case RearHitch:
			working = fresh(tractor.rearHitch) && tractor.hitchInWork;
			break;
		default:
			working = true;
			break;
	}
	const float width = config.width_mm() / 1000.0f;
	const float areaPerMinute = speed / 0.06f * width; // m2/min
	const bool moving = speed >= Controller::STANDSTILL_KMH;
	working = working && moving;
	revsPerArea = (moving && areaPerMinute > 0) ? pto / areaPerMinute : 0;
	if (working && lastArea)
	{
		area += areaPerMinute * (now - lastArea) / 60000.0;
	}
	lastArea = now;

	if (saveNeeded && now - saveTime >= SAVE_DELAY_MS)
	{
		hal.save(config);
		saveNeeded = false;
	}
	if (diagnostics)
	{
		diagnostics->update();
	}

	// Task Controller
	if (tc && tc->get_is_connected())
	{
		int index = 0;
		auto report = [&](std::uint16_t element, DataDescriptionIndex dataIndex, std::int32_t step) {
			std::int32_t value = 0;
			on_tc_request(element, ddi(dataIndex), value, this);
			if (std::abs(value - lastTc[index]) >= step)
			{
				lastTc[index] = value;
				tc->on_value_changed_trigger(element, ddi(dataIndex));
			}
			index++;
		};
		report(ddop::DEVICE, DataDescriptionIndex::ActualWorkState, 1);
		report(ddop::FRAME, DataDescriptionIndex::ActualRevolutionsPerTime, 100000); // 10 rpm
		report(ddop::FRAME, DataDescriptionIndex::ActualCountPerAreaApplicationRate, 50);
		for (int i = 0; i < CIRCUITS; i++)
		{
			report(ddop::CIRCUIT_1 + i, DataDescriptionIndex::SetpointDownforcePressure, 1);
			report(ddop::CIRCUIT_1 + i, DataDescriptionIndex::ActualDownforcePressure, PASCAL_PER_BAR);
		}
	}

	// Virtual Terminal
	const bool connected = vt && vt->get_is_connected();
	if (!connected)
	{
		if (wasConnected)
		{
			controller.set_enabled(false); // nobody can see or stop it any more
			leave_test();
		}
		wasConnected = false;
		events.clear();
		return;
	}
	if (!wasConnected)
	{
		wasConnected = true;
		sentNumbers.clear();
		sentTexts.clear();
		sentFills.clear();
		alarmShown = false;
		mask = pool::DM_MAIN;
		vt->send_change_active_mask(0, mask);
	}
	std::vector<Event> toHandle;
	toHandle.swap(events);
	for (const auto &event : toHandle)
	{
		handle(event);
	}

	sendBudget = 25;
	update_alarm();
	for (const auto &setting : page_settings())
	{
		number(setting.first, *setting.second.value + setting.second.offset);
	}
	auto led = [&](std::uint16_t id, bool on) { fill(id, on ? pool::FILL_GREEN : pool::FILL_GREY); };
	const bool fault = std::any_of(controller.fault, controller.fault + ANALOGS, [](Fault f) { return Fault::None != f; });

	if (pool::DM_MAIN == mask)
	{
		fill(pool::OBJ_STATUS, fault ? pool::FILL_RED : (controller.get_enabled() ? pool::FILL_GREEN : pool::FILL_GREY));
		text(pool::STR_STATUS, fault ? (english ? "  FAULT" : "   HIBA") : (controller.get_enabled() ? (english ? "    ON" : "    BE") : (english ? "   OFF" : "    KI")), 10);
		static constexpr std::uint16_t LEDS[] = { pool::LED_C1, pool::LED_C2, pool::LED_C3 };
		static constexpr std::uint16_t CYLINDERS[] = { pool::CYL1, pool::CYL2, pool::CYL3 };
		static constexpr std::uint16_t ACTUAL[] = { pool::OUT_ACTUAL1, pool::OUT_ACTUAL2, pool::OUT_ACTUAL3 };
		static constexpr std::uint16_t DUTY[] = { pool::OUT_DUTY1, pool::OUT_DUTY2, pool::OUT_DUTY3 };
		for (int i = 0; i < CIRCUITS; i++)
		{
			const auto &circuit = config.circuit[i];
			const int sensor = std::max(0, std::min<int>(circuit.sensor, ANALOGS - 1));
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
		number(pool::OUT_AREA, round_to_int(area / 100));
		text(pool::STR_WORK, working ? (english ? "YES" : "IGEN") : (english ? "NO" : "NEM"), 4);
	}
	else if (pool::DM_CAL == mask)
	{
		text(pool::STR_CAL_CH, "AIN" + std::to_string(calChannel) + (SUPPLY_ANALOG == calChannel ? (english ? " SUP" : " T\xC1P") : ""), 10);
		number(pool::OUT_CAL_RAW, not_negative(round_to_int(controller.milliVolts[calChannel])));
		const float value = controller.bar[calChannel];
		number(pool::OUT_CAL_VALUE, (config.analog[calChannel].fine ? round_to_int(value * 10) : round_to_int(value) * 10) + PRESSURE_OFFSET);
	}
	else if (pool::DM_OUT == mask)
	{
		static const char *const NAMES[2][CIRCUITS] = { { "1 Kocsi", "2 S\xE1vtiszt\xEDt\xF3", "3 Lez\xE1r\xF3" }, { "1 Carriage", "2 Row cleaner", "3 Closer" } };
		text(pool::STR_OUT_CH, NAMES[english][outCircuit], 13);
	}
	else if (pool::DM_TEST == mask)
	{
		const bool test = controller.get_test();
		fill(pool::OBJ_TEST, test ? pool::FILL_ORANGE : pool::FILL_GREY);
		text(pool::STR_TEST, test ? (english ? "   TEST" : "  TESZT") : (english ? "   OFF" : "    KI"), 10);
		for (int i = 0; i < OUTPUTS; i++)
		{
			static constexpr std::uint16_t STEP = pool::IN_TEST2 - pool::IN_TEST1;
			const float duty = controller.get_test_output(i + 1);
			number(pool::IN_TEST1 + i * STEP, round_to_int(duty * 100) + 100);
			led(pool::LED_T1 + i * STEP, test && 0 != duty);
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
	else if (pool::DM_BUS == mask)
	{
		auto show = [&](std::uint16_t ledId, std::uint16_t id, const BusValue &value, float scale) {
			led(ledId, fresh(value));
			number(id, fresh(value) ? round_to_int(value.value * scale) : 0);
		};
		show(pool::LED_GSPEED, pool::OUT_GSPEED, tractor.ground, 10);
		show(pool::LED_WSPEED, pool::OUT_WSPEED, tractor.wheel, 10);
		show(pool::LED_MSPEED, pool::OUT_MSPEED, tractor.machine, 10);
		show(pool::LED_RPTO, pool::OUT_RPTO, tractor.rearPto, 1);
		show(pool::LED_FPTO, pool::OUT_FPTO, tractor.frontPto, 1);
		show(pool::LED_RHITCH, pool::OUT_RHITCH, tractor.rearHitch, 10);
		text(pool::STR_SPEED_SRC, speedSource, 10);
		text(pool::STR_TC, tc->get_is_connected() ? "OK" : (english ? "NONE" : "NINCS"), 10);
		number(pool::OUT_REVS2, round_to_int(revsPerArea * 100));
	}
	else if (pool::DM_GEO == mask)
	{
		number(pool::OUT_WIDTH, config.width_mm());
	}
}

// --- Task Controller -----------------------------------------------------------------------

bool App::on_tc_request(std::uint16_t element, std::uint16_t dataIndex, std::int32_t &value, void *parent)
{
	auto &app = *static_cast<App *>(parent);
	const std::lock_guard<std::recursive_mutex> lock(app.mutex);
	value = 0;
	if (element >= ddop::CIRCUIT_1 && element < ddop::CIRCUIT_1 + CIRCUITS)
	{
		const auto &circuit = app.config.circuit[element - ddop::CIRCUIT_1];
		if (ddi(DataDescriptionIndex::SetpointDownforcePressure) == dataIndex)
		{
			value = circuit.target * (PASCAL_PER_BAR / 10);
			return true;
		}
		if (ddi(DataDescriptionIndex::ActualDownforcePressure) == dataIndex)
		{
			value = round_to_int(app.controller.bar[std::max(0, std::min<int>(circuit.sensor, ANALOGS - 1))] * PASCAL_PER_BAR);
			return true;
		}
		return false;
	}
	switch (static_cast<DataDescriptionIndex>(dataIndex))
	{
		case DataDescriptionIndex::ActualWorkState:
			value = app.working ? 1 : 0;
			return true;
		case DataDescriptionIndex::TotalArea:
			value = round_to_int(app.area);
			return true;
		case DataDescriptionIndex::ActualRevolutionsPerTime:
			value = round_to_int(app.pto * 10000.0);
			return true;
		case DataDescriptionIndex::ActualCountPerAreaApplicationRate:
			value = round_to_int(app.revsPerArea * 1000.0);
			return true;
		default:
			return false;
	}
}

bool App::on_tc_command(std::uint16_t element, std::uint16_t dataIndex, std::int32_t value, void *parent)
{
	auto &app = *static_cast<App *>(parent);
	const std::lock_guard<std::recursive_mutex> lock(app.mutex);
	if (element >= ddop::CIRCUIT_1 && element < ddop::CIRCUIT_1 + CIRCUITS && ddi(DataDescriptionIndex::SetpointDownforcePressure) == dataIndex)
	{
		// A prescription map sets the target. It is not saved to the flash.
		app.config.circuit[element - ddop::CIRCUIT_1].target = not_negative(std::min<std::int32_t>(value / (PASCAL_PER_BAR / 10), MAX_TARGET));
		return true;
	}
	return false;
}
