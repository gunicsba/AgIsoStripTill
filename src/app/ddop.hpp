// The strip-till's own part of the device description. The base (AgIsoImplementBase) describes the geometry.
#pragma once
#include "../core/config.hpp"
#include "agiso_implement/implement.hpp"

#include <string>

namespace ddop
{
	constexpr std::uint16_t CIRCUIT_1 = agiso::ddop::FIRST_OWN_ELEMENT; // element number, and the next ones

	bool extend(isobus::DeviceDescriptorObjectPool &pool, bool english);

	// The base's names in Hungarian, and "Frame" for its "Boom"
	std::string translate(const std::string &text, bool english);
}
