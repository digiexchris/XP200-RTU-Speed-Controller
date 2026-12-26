// SPDX-License-Identifier: MIT

#include "service/sink.hpp"

#include <array>
#include <charconv>
#include <cstddef>

namespace Spindle
{
	void WriteNumber(Sink &aSink, std::int32_t aNumber)
	{
		std::array<char, 12U> digits{}; // enough for any number and the 0 at the end
		static_cast<void>(std::to_chars(digits.begin(), digits.end(), aNumber));
		aSink.Write(std::string_view{digits.data()});
	}

	void WriteHex(Sink &aSink, std::uint8_t aByte)
	{
		constexpr std::string_view digits{"0123456789ABCDEF"};
		constexpr std::uint32_t base{16U};
		const std::uint32_t value{static_cast<std::uint32_t>(aByte)};
		aSink.Write(digits.substr(static_cast<std::size_t>(value / base), 1U));
		aSink.Write(digits.substr(static_cast<std::size_t>(value % base), 1U));
	}
}
