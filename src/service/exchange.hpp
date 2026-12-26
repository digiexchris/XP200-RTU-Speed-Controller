// SPDX-License-Identifier: MIT

#ifndef SERVICE_EXCHANGE_HPP
#define SERVICE_EXCHANGE_HPP

// Messages to the drive by way of a Backend, and explanations of its replies. No Zephyr and
// no hardware.

#include "control/message.hpp"
#include "service/commands.hpp"
#include "service/sink.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace Spindle
{
	constexpr std::uint8_t readParametersCode{0x03U};
	constexpr std::uint8_t readStatusCode{0x04U};
	constexpr std::size_t maxValueCount{8U}; // per message

	void PutWord(Message &aMessage, std::uint32_t aValue);
	[[nodiscard]] bool IsRefusal(const Message &aMessage);

	// Returns true if the drive did what the message asks. Else explains why not.
	[[nodiscard]] bool Explain(Answer anAnswer, const Message &aMessage, Sink &aSink);

	struct Values
	{
		std::array<std::int16_t, maxValueCount> myValues{};
		Message myReply;
		Answer myAnswer{Answer::NoReply};
		bool myIsValid{false};
	};

	[[nodiscard]] Values Read(Backend &aBackend, std::uint8_t aCode, std::uint32_t anAddress, std::size_t aCount);
	[[nodiscard]] bool ExplainValues(const Values &someValues, Sink &aSink);
}

#endif
