#include "ddop.hpp"
#include "isobus/isobus/can_constants.hpp"
#include "isobus/isobus/isobus_standard_data_description_indices.hpp"

using namespace isobus;
using Element = task_controller_object::DeviceElementObject;
using ProcessData = task_controller_object::DeviceProcessDataObject;

namespace
{
	constexpr std::uint8_t DEFAULT_SET = static_cast<std::uint8_t>(ProcessData::PropertiesBit::MemberOfDefaultSet);
	constexpr std::uint8_t SETTABLE = static_cast<std::uint8_t>(ProcessData::PropertiesBit::Settable);
	constexpr std::uint8_t ON_CHANGE = static_cast<std::uint8_t>(ProcessData::AvailableTriggerMethods::OnChange);
	constexpr std::uint8_t ON_TIME = static_cast<std::uint8_t>(ProcessData::AvailableTriggerMethods::TimeInterval);

	const char *const NAMES[2][CIRCUITS] = { { "Kocsi", "Savtisztito", "Lezaro" }, { "Carriage", "Row cleaner", "Closer" } };
}

bool ddop::extend(DeviceDescriptorObjectPool &pool, bool english)
{
	enum : std::uint16_t
	{
		BAR = agiso::ddop::FIRST_OWN_OBJECT,
		RPM,
		REVS,
		FIRST_FREE
	};
	std::uint16_t next = FIRST_FREE;
	bool ok = pool.add_device_value_presentation("bar", 0, 0.00001f, 1, BAR) && // Pa
	  pool.add_device_value_presentation("1/min", 0, 0.0001f, 0, RPM) &&
	  pool.add_device_value_presentation("/m2", 0, 0.001f, 2, REVS);

	auto process = [&](std::uint16_t parent, const char *text, DataDescriptionIndex index, std::uint16_t unit, std::uint8_t properties, std::uint8_t triggers) {
		ok = ok && pool.add_device_process_data(text, static_cast<std::uint16_t>(index), unit, properties, triggers, next) && agiso::ddop::add_child(pool, parent, next);
		next++;
	};

	process(agiso::ddop::BOOM_OBJECT, english ? "PTO speed" : "TLT fordulat", DataDescriptionIndex::ActualRevolutionsPerTime, RPM, DEFAULT_SET, ON_CHANGE | ON_TIME);
	// There is no DDI for revolutions per area; the general "count per area" is the closest one
	process(agiso::ddop::BOOM_OBJECT, english ? "PTO revs/m2" : "TLT ford/m2", DataDescriptionIndex::ActualCountPerAreaApplicationRate, REVS, DEFAULT_SET, ON_CHANGE | ON_TIME);

	for (int i = 0; i < CIRCUITS; i++)
	{
		const std::uint16_t circuit = next++;
		ok = ok && pool.add_device_element(NAMES[english][i], static_cast<std::uint16_t>(CIRCUIT_1 + i), agiso::ddop::DEVICE_OBJECT, Element::Type::Function, circuit);
		process(circuit, english ? "Target pressure" : "Cel nyomas", DataDescriptionIndex::SetpointDownforcePressure, BAR, DEFAULT_SET | SETTABLE, ON_CHANGE);
		process(circuit, english ? "Actual pressure" : "Akt nyomas", DataDescriptionIndex::ActualDownforcePressure, BAR, DEFAULT_SET, ON_CHANGE | ON_TIME);
	}
	return ok;
}

std::string ddop::translate(const std::string &text, bool english)
{
	struct Name
	{
		const char *base, *hungarian;
	};
	static constexpr Name NAMES_OF_THE_BASE[] = {
		{ "Device", "Gep" },
		{ "Work state", "Munkahelyzet" },
		{ "Default data", "Alapadatok" },
		{ "Connector", "Csatlakozas" },
		{ "Type", "Tipus" },
		{ "Boom", "Vaz" },
		{ "Working width", "Szelesseg" },
		{ "Area", "Terulet" },
		{ "Section", "Szakasz" },
		{ "Sections", "Szakaszok" },
		{ "Width", "Szelesseg" },
	};
	if (english)
	{
		return ("Boom" == text) ? "Frame" : text;
	}
	for (const Name &name : NAMES_OF_THE_BASE)
	{
		if (name.base == text)
		{
			return name.hungarian;
		}
	}
	return text;
}
