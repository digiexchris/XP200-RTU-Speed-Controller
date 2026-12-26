// SPDX-License-Identifier: MIT

#include "panel/panel.hpp"

#include <algorithm>
#include <limits>

namespace Spindle
{
	namespace
	{
		constexpr std::uint32_t settleTimeMs{20};
		constexpr std::uint32_t eStopReleaseTimeMs{50};
		constexpr std::uint8_t minCountsPerStep{1U};

		SelectorPosition GetPosition(const Pins &somePins)
		{
			SelectorPosition position{SelectorPosition::Off};
			if (somePins.myIsForwardClosed && somePins.myIsReverseClosed)
			{
				position = SelectorPosition::Unknown;
			}
			else if (somePins.myIsForwardClosed)
			{
				position = SelectorPosition::Forward;
			}
			else if (somePins.myIsReverseClosed)
			{
				position = SelectorPosition::Reverse;
			}
			else
			{
				// Neither contact is closed: Off.
			}
			return position;
		}
	}

	Panel::Panel(std::uint8_t aCountsPerStep)
		: mySelector{SelectorPosition::Off, settleTimeMs}, myEStop{true, eStopReleaseTimeMs},
		  myJogForward{false, settleTimeMs}, myJogReverse{false, settleTimeMs}, myAlarmClear{false, settleTimeMs}, myHold{false, settleTimeMs}, myNextGear{false, settleTimeMs}, myPreviousGear{false, settleTimeMs}, myCountsPerStep{std::max(aCountsPerStep, minCountsPerStep)}
	{
	}

	Inputs Panel::Update(const Pins &somePins, std::uint32_t anElapsedMs)
	{
		const SelectorPosition position{GetPosition(somePins)};
		if (myIsFirst)
		{
			// What is already on at power-up must not look like a change.
			myIsFirst = false;
			myLastCount = somePins.myEncoderCount;
			mySelector.Reset(position);
			myJogForward.Reset(somePins.myIsJogForwardClosed);
			myJogReverse.Reset(somePins.myIsJogReverseClosed);
			myAlarmClear.Reset(somePins.myIsAlarmClearClosed);
			myHold.Reset(somePins.myIsHoldClosed);
			myNextGear.Reset(somePins.myIsNextGearClosed);
			myPreviousGear.Reset(somePins.myIsPreviousGearClosed);
		}

		if (somePins.myIsEStopOpen)
		{
			// Pressing it counts at once; only the release is debounced.
			myEStop.Reset(true);
		}

		Inputs inputs{};
		inputs.myEncoderSteps = TakeSteps(somePins.myEncoderCount);
		inputs.mySelector = mySelector.Update(position, anElapsedMs);
		inputs.myIsEStopPressed = myEStop.Update(somePins.myIsEStopOpen, anElapsedMs);
		inputs.myIsJogForwardPressed = myJogForward.Update(somePins.myIsJogForwardClosed, anElapsedMs);
		inputs.myIsJogReversePressed = myJogReverse.Update(somePins.myIsJogReverseClosed, anElapsedMs);
		inputs.myIsAlarmClearPressed = myAlarmClear.Update(somePins.myIsAlarmClearClosed, anElapsedMs);
		inputs.myIsHoldPressed = myHold.Update(somePins.myIsHoldClosed, anElapsedMs);
		inputs.myIsNextGearPressed = myNextGear.Update(somePins.myIsNextGearClosed, anElapsedMs);
		inputs.myIsPreviousGearPressed = myPreviousGear.Update(somePins.myIsPreviousGearClosed, anElapsedMs);
		return inputs;
	}

	std::int32_t Panel::TakeSteps(std::int32_t aCount)
	{
		// The distance in 64 bits, the short way round if the count wrapped around.
		constexpr std::int64_t range{4294967296};
		std::int64_t moved{static_cast<std::int64_t>(aCount) - static_cast<std::int64_t>(myLastCount)};
		if (moved > std::numeric_limits<std::int32_t>::max())
		{
			moved -= range;
		}
		else if (moved < std::numeric_limits<std::int32_t>::min())
		{
			moved += range;
		}
		else
		{
			// It didn't wrap around.
		}
		myLastCount = aCount;

		// Part steps stay for the next time, which also keeps an encoder that trembles on
		// an edge from making steps.
		const std::int64_t total{moved + static_cast<std::int64_t>(myPartStep)};
		const bool isBackwards{total < 0};
		const std::uint32_t distance{static_cast<std::uint32_t>(isBackwards ? -total : total)};
		const std::uint32_t countsPerStep{static_cast<std::uint32_t>(myCountsPerStep)};
		const std::int64_t steps{static_cast<std::int64_t>(distance / countsPerStep)};
		const std::int64_t partStep{static_cast<std::int64_t>(distance % countsPerStep)};
		myPartStep = static_cast<std::int32_t>(isBackwards ? -partStep : partStep);
		return static_cast<std::int32_t>(isBackwards ? -steps : steps);
	}
}
