// SPDX-License-Identifier: MIT

#ifndef PANEL_PANEL_HPP
#define PANEL_PANEL_HPP

// Turns the state of the panel's pins into inputs for the state machine. No Zephyr
// and no hardware.

#include "machine/machine.hpp"
#include "panel/debouncer.hpp"

#include <cstdint>

namespace Spindle
{
	// One reading of all pins. The defaults are the safe ones.
	struct Pins
	{
		std::int32_t myEncoderCount{0}; // position since power-up; may wrap around
		bool myIsEStopOpen{true};		// a pressed button or a broken wire
		bool myIsForwardClosed{false};
		bool myIsReverseClosed{false};
		bool myIsJogForwardClosed{false};
		bool myIsJogReverseClosed{false};
		bool myIsAlarmClearClosed{false};
		bool myIsHoldClosed{false};
		bool myIsNextGearClosed{false};
		bool myIsPreviousGearClosed{false};
	};

	class Panel
	{
	public:
		// The counts that the encoder makes per click. 0 counts as 1.
		explicit Panel(std::uint8_t aCountsPerStep);

		[[nodiscard]] Inputs Update(const Pins &somePins, std::uint32_t anElapsedMs);

	private:
		[[nodiscard]] std::int32_t TakeSteps(std::int32_t aCount);

		std::int32_t myLastCount{0};
		std::int32_t myPartStep{0};
		Debouncer<SelectorPosition> mySelector;
		Debouncer<bool> myEStop;
		Debouncer<bool> myJogForward;
		Debouncer<bool> myJogReverse;
		Debouncer<bool> myAlarmClear;
		Debouncer<bool> myHold;
		Debouncer<bool> myNextGear;
		Debouncer<bool> myPreviousGear;
		std::uint8_t myCountsPerStep;
		bool myIsFirst{true};
	};
}

#endif
