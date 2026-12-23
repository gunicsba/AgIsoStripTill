// Device description for the Task Controller, built from the geometry page.
#pragma once
#include "../core/config.hpp"
#include "isobus/isobus/can_NAME.hpp"
#include "isobus/isobus/isobus_device_descriptor_object_pool.hpp"

#include <memory>

namespace ddop
{
	// Element numbers
	constexpr std::uint16_t DEVICE = 0;
	constexpr std::uint16_t CONNECTOR = 1;
	constexpr std::uint16_t FRAME = 2;
	constexpr std::uint16_t CIRCUIT_1 = 3; // and the next ones

	std::shared_ptr<isobus::DeviceDescriptorObjectPool> build(const Config &config, isobus::NAME name, bool english);
}
