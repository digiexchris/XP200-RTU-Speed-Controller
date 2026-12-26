// SPDX-License-Identifier: MIT

#ifndef CONTROL_SETTINGS_HPP
#define CONTROL_SETTINGS_HPP

// Which of the drive's parameters may be written, and with what. No Zephyr and no hardware.

#include <cstdint>

namespace Spindle
{
	// The manual describes the parameter and lets users write it. It warns that the drive
	// may misbehave after a write to any other.
	[[nodiscard]] bool IsWritable(std::uint16_t aParameter);

	// The controller writes these itself while it works: Pr098, Pr121 and Pr137.
	[[nodiscard]] bool IsControlled(std::uint16_t aParameter);

	// False if the e-stop, starting and stopping, or the Modbus link would no longer work.
	[[nodiscard]] bool IsSafe(std::uint16_t aParameter, std::int16_t aValue);

	// The drive only uses a new value after it has been off and on again.
	[[nodiscard]] bool NeedsRestart(std::uint16_t aParameter);

	// The ones that the panel uses itself.
	constexpr std::uint16_t maxSpeedParameter{75U};
	constexpr std::uint16_t enabledParameter{98U};
	constexpr std::uint16_t forcedInputsParameter{121U};
	constexpr std::uint16_t speedParameter{137U};

	// Pr153, the hysteresis of the output NEAR. The drive only uses it for position control,
	// so it can show whether the drive has restarted: if a value that wasn't stored is gone.
	constexpr std::uint16_t markerParameter{153U};
}

#endif
