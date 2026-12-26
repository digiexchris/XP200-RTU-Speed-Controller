// SPDX-License-Identifier: MIT

#ifndef SERVICE_PARAMETERS_HPP
#define SERVICE_PARAMETERS_HPP

#include "service/sink.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace Spindle
{
	// All parameters that the drive's manual describes: Pr000 to Pr207. Empty: the drive
	// refused to read it.
	constexpr std::size_t parameterCount{208U};
	using ParameterSet = std::array<std::optional<std::int16_t>, parameterCount>;

	void WriteParameterName(Sink &aSink, std::int32_t aNumber); // such as Pr004
}

#endif
