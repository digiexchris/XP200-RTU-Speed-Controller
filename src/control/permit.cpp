// SPDX-License-Identifier: MIT

#include "control/permit.hpp"

#include "control/settings.hpp"

namespace Spindle
{
	namespace
	{
		constexpr std::uint32_t readParametersCode{0x03U};
		constexpr std::uint32_t readStatusCode{0x04U};
		constexpr std::uint32_t writeParameterCode{0x06U};
		constexpr std::uint32_t testLinkCode{0x08U};
		constexpr std::uint32_t clearAlarmCode{0x43U};
		constexpr std::uint32_t writeLength{4U};

		std::uint16_t Combine(std::uint8_t aHighByte, std::uint8_t aLowByte)
		{
			constexpr std::uint32_t byteBase{256U};
			return static_cast<std::uint16_t>((static_cast<std::uint32_t>(aHighByte) * byteBase) + static_cast<std::uint32_t>(aLowByte));
		}

		bool IsSafeWrite(const Message &aMessage)
		{
			const std::uint16_t parameter{Combine(aMessage.myData[0], aMessage.myData[1])};
			const std::int16_t value{static_cast<std::int16_t>(Combine(aMessage.myData[2], aMessage.myData[3]))};
			return (static_cast<std::uint32_t>(aMessage.myLength) == writeLength) && IsWritable(parameter) && IsSafe(parameter, value);
		}
	}

	Verdict Check(const Message &aMessage, bool anIsRaw)
	{
		const std::uint32_t code{static_cast<std::uint32_t>(aMessage.myCode)};
		Verdict verdict{Verdict::Forbidden};
		if ((code == readParametersCode) || (code == readStatusCode))
		{
			verdict = Verdict::Allowed;
		}
		else if ((code == clearAlarmCode) || (code == testLinkCode) || ((code == writeParameterCode) && IsSafeWrite(aMessage)))
		{
			verdict = anIsRaw ? Verdict::Allowed : Verdict::NeedsRaw;
		}
		else
		{
			// Not known to be safe. Storing isn't: the drive also keeps whether it is enabled.
		}
		return verdict;
	}
}
