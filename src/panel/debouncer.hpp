// SPDX-License-Identifier: MIT

#ifndef PANEL_DEBOUNCER_HPP
#define PANEL_DEBOUNCER_HPP

#include "machine/countdown.hpp"

#include <cstdint>

namespace Spindle
{
	// Follows a value once it has stayed the same for a while. A change is never taken
	// from a single reading, however long ago the one before it was.
	template <typename T>
	class Debouncer
	{
	public:
		Debouncer(T anInitialValue, std::uint32_t aSettleTimeMs)
			: mySettleTimeMs{aSettleTimeMs}, myValue{anInitialValue}, myCandidate{anInitialValue}
		{
		}

		T Update(T aReading, std::uint32_t anElapsedMs)
		{
			if (aReading != myCandidate)
			{
				myCandidate = aReading;
				myTimeLeftMs = mySettleTimeMs;
			}
			else
			{
				myTimeLeftMs = CountDown(myTimeLeftMs, anElapsedMs);
			}

			if (myTimeLeftMs == 0U)
			{
				myValue = myCandidate;
			}
			return myValue;
		}

		void Reset(T aValue)
		{
			myValue = aValue;
			myCandidate = aValue;
			myTimeLeftMs = 0U;
		}

	private:
		std::uint32_t mySettleTimeMs;
		std::uint32_t myTimeLeftMs{0U};
		T myValue;
		T myCandidate;
	};
}

#endif
