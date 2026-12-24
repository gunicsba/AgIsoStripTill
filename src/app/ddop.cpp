#include "ddop.hpp"
#include "isobus/isobus/can_constants.hpp"
#include "isobus/isobus/isobus_standard_data_description_indices.hpp"

#include <array>
#include <cstdio>
#include <string>

using namespace isobus;
using Element = task_controller_object::DeviceElementObject;
using ProcessData = task_controller_object::DeviceProcessDataObject;

namespace
{
	constexpr std::uint8_t DEFAULT_SET = static_cast<std::uint8_t>(ProcessData::PropertiesBit::MemberOfDefaultSet);
	constexpr std::uint8_t SETTABLE = static_cast<std::uint8_t>(ProcessData::PropertiesBit::Settable);
	constexpr std::uint8_t ON_CHANGE = static_cast<std::uint8_t>(ProcessData::AvailableTriggerMethods::OnChange);
	constexpr std::uint8_t ON_TIME = static_cast<std::uint8_t>(ProcessData::AvailableTriggerMethods::TimeInterval);
	constexpr std::uint8_t TOTAL = static_cast<std::uint8_t>(ProcessData::AvailableTriggerMethods::Total);
	constexpr std::uint16_t MM = 900, M = 901, M2 = 902, BAR = 903, RPM = 904, REVS = 905;

	static const char *const NAMES[2][CIRCUITS] = { { "Kocsi", "Savtisztito", "Lezaro" }, { "Carriage", "Row cleaner", "Closer" } };

	std::uint16_t ddi(DataDescriptionIndex index)
	{
		return static_cast<std::uint16_t>(index);
	}
}

std::shared_ptr<DeviceDescriptorObjectPool> ddop::build(const Config &config, NAME name, bool english)
{
	auto pool = std::make_shared<DeviceDescriptorObjectPool>(3);
	bool ok = true;
	std::uint16_t next = 10;

	auto element = [&](const char *text, std::uint16_t number, std::uint16_t parent, Element::Type type) {
		const std::uint16_t id = next++;
		ok &= pool->add_device_element(text, number, parent, type, id);
		return id;
	};
	auto link = [&](std::uint16_t parent, std::uint16_t child) {
		std::static_pointer_cast<Element>(pool->get_object_by_id(parent))->add_reference_to_child_object(child);
	};
	auto process = [&](std::uint16_t parent, const char *text, DataDescriptionIndex index, std::uint16_t unit, std::uint8_t properties, std::uint8_t triggers) {
		ok &= pool->add_device_process_data(text, ddi(index), unit, properties, triggers, next);
		link(parent, next++);
	};
	auto property = [&](std::uint16_t parent, const char *text, DataDescriptionIndex index, std::int32_t value, std::uint16_t unit) {
		ok &= pool->add_device_property(text, value, ddi(index), unit, next);
		link(parent, next++);
	};

	// The structure label changes with the geometry and the names, so the TC does not reuse an old description
	const auto &geometry = config.geometry;
	std::uint32_t names = 0;
	for (const char *text : NAMES[english])
	{
		for (; *text; text++)
		{
			names = names * 31 + static_cast<std::uint8_t>(*text);
		}
	}
	const std::uint32_t mix = (names + static_cast<std::uint32_t>(geometry.rows * 31 + geometry.spacing_mm * 7919 + geometry.connection * 104729 + geometry.x_mm * 13 + geometry.y_mm * 65537)) & 0xFFFFFF;
	char label[8];
	std::snprintf(label, sizeof(label), "%c%06X", english ? 'E' : 'H', static_cast<unsigned int>(mix));
	const std::array<std::uint8_t, 7> localization = { static_cast<std::uint8_t>(english ? 'e' : 'h'), static_cast<std::uint8_t>(english ? 'n' : 'u'), 0x50, 0x00, 0x55, 0x55, 0xFF };
	ok &= pool->add_device("Strip-till", "0.1.0", "1", label, localization, {}, name.get_full_name());

	const auto device = element("Strip-till", DEVICE, 0, Element::Type::Device);
	process(device, english ? "Work state" : "Munkahelyzet", DataDescriptionIndex::ActualWorkState, NULL_OBJECT_ID, DEFAULT_SET, ON_CHANGE);
	process(device, "Default PD", DataDescriptionIndex::RequestDefaultProcessData, NULL_OBJECT_ID, 0, TOTAL);

	static constexpr std::int32_t CONNECTIONS[] = { 3, 2, 1, 8 }; // DDI 157: three-point mounted, semi-mounted, drawbar, ball type
	const auto connector = element(english ? "Connector" : "Csatlakozas", CONNECTOR, device, Element::Type::Connector);
	property(connector, "X", DataDescriptionIndex::DeviceElementOffsetX, 0, MM);
	property(connector, "Y", DataDescriptionIndex::DeviceElementOffsetY, 0, MM);
	property(connector, english ? "Type" : "Tipus", DataDescriptionIndex::ConnectorType, CONNECTIONS[geometry.connection & 3], NULL_OBJECT_ID);

	const auto frame = element(english ? "Frame" : "Vaz", FRAME, device, Element::Type::Function);
	property(frame, "X", DataDescriptionIndex::DeviceElementOffsetX, -geometry.x_mm, MM); // X points forward, the tools are behind
	property(frame, "Y", DataDescriptionIndex::DeviceElementOffsetY, geometry.y_mm, MM);
	property(frame, english ? "Width" : "Szelesseg", DataDescriptionIndex::ActualWorkingWidth, config.width_mm(), M);
	process(frame, english ? "Area" : "Terulet", DataDescriptionIndex::TotalArea, M2, DEFAULT_SET, TOTAL);
	process(frame, english ? "PTO speed" : "TLT fordulat", DataDescriptionIndex::ActualRevolutionsPerTime, RPM, DEFAULT_SET, ON_CHANGE | ON_TIME);
	// There is no DDI for revolutions per area; the general "count per area" is the closest one
	process(frame, english ? "PTO revs/m2" : "TLT ford/m2", DataDescriptionIndex::ActualCountPerAreaApplicationRate, REVS, DEFAULT_SET, ON_CHANGE | ON_TIME);

	for (int i = 0; i < CIRCUITS; i++)
	{
		const auto circuit = element(NAMES[english][i], CIRCUIT_1 + i, device, Element::Type::Function);
		process(circuit, english ? "Target pressure" : "Cel nyomas", DataDescriptionIndex::SetpointDownforcePressure, BAR, DEFAULT_SET | SETTABLE, ON_CHANGE);
		process(circuit, english ? "Actual pressure" : "Akt nyomas", DataDescriptionIndex::ActualDownforcePressure, BAR, DEFAULT_SET, ON_CHANGE | ON_TIME);
	}

	ok &= pool->add_device_value_presentation("mm", 0, 1.0f, 0, MM);
	ok &= pool->add_device_value_presentation("m", 0, 0.001f, 2, M);
	ok &= pool->add_device_value_presentation("ha", 0, 0.0001f, 2, M2);
	ok &= pool->add_device_value_presentation("bar", 0, 0.00001f, 1, BAR); // Pa
	ok &= pool->add_device_value_presentation("1/min", 0, 0.0001f, 0, RPM);
	ok &= pool->add_device_value_presentation("/m2", 0, 0.001f, 2, REVS);
	return ok ? pool : nullptr;
}
