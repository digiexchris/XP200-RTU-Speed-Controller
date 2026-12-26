// SPDX-License-Identifier: MIT

#include "service/parameters.hpp"

namespace Spindle
{
	void WriteParameterName(Sink &aSink, std::int32_t aNumber)
	{
		constexpr std::int32_t threeDigits{100};
		constexpr std::int32_t twoDigits{10};
		aSink.Write("Pr");
		if (aNumber < threeDigits)
		{
			aSink.Write("0");
		}
		if (aNumber < twoDigits)
		{
			aSink.Write("0");
		}
		WriteNumber(aSink, aNumber);
	}
}
