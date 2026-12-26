// SPDX-License-Identifier: MIT

#ifndef CONTROL_MESSAGE_HPP
#define CONTROL_MESSAGE_HPP

#include <array>
#include <cstddef>
#include <cstdint>

namespace Spindle
{
	// A Modbus message without its station number and CRC.
	struct Message
	{
		// Enough for 8 values, the most that the drive handles at once.
		static constexpr std::size_t maxLength{20U};

		std::array<std::uint8_t, maxLength> myData{};
		std::uint8_t myLength{0U};
		std::uint8_t myCode{0U};
	};
}

#endif
