// SPDX-License-Identifier: MIT

#include "service/networkstatus.hpp"

#include <algorithm>
#include <string_view>

namespace Spindle
{
	bool operator==(const NetworkStatus &aStatus, const NetworkStatus &anOther)
	{
		return (aStatus.myMode == anOther.myMode) && (aStatus.myAddress == anOther.myAddress) && (aStatus.myName == anOther.myName);
	}

	bool HasAddress(const NetworkStatus &aStatus)
	{
		return std::any_of(aStatus.myAddress.begin(), aStatus.myAddress.end(), [](std::uint8_t aPart)
						   { return static_cast<std::uint32_t>(aPart) != 0U; });
	}

	void WriteAddress(Sink &aSink, const NetworkStatus &aStatus)
	{
		if (HasAddress(aStatus))
		{
			std::string_view separator{""};
			for (const std::uint8_t part : aStatus.myAddress)
			{
				aSink.Write(separator);
				WriteNumber(aSink, static_cast<std::int32_t>(part));
				separator = ".";
			}
		}
	}
}
