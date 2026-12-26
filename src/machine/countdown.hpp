// SPDX-License-Identifier: MIT

#ifndef MACHINE_COUNTDOWN_HPP
#define MACHINE_COUNTDOWN_HPP

#include <cstdint>

namespace Spindle
{
	// The time left after some time has passed, never below 0.
	[[nodiscard]] inline std::uint32_t CountDown(std::uint32_t aTimeLeftMs, std::uint32_t anElapsedMs)
	{
		return (aTimeLeftMs > anElapsedMs) ? (aTimeLeftMs - anElapsedMs) : 0U;
	}

	// The next value of a total that is only compared with an earlier one. Starts again at 0
	// after the highest.
	[[nodiscard]] inline std::uint32_t CountUp(std::uint32_t aTotal) { return (aTotal < 4294967295U) ? (aTotal + 1U) : 0U; }
}

#endif
