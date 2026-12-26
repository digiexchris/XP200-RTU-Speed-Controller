// SPDX-License-Identifier: MIT

#ifndef CONTROL_PERMIT_HPP
#define CONTROL_PERMIT_HPP

// Which messages may be sent by hand.

#include "control/message.hpp"

#include <cstdint>

namespace Spindle
{
	enum class Verdict : std::uint8_t
	{
		Allowed,
		NeedsRaw, // only while the program itself sends nothing
		Forbidden // could keep the e-stop from working, or damage the drive's settings
	};

	[[nodiscard]] Verdict Check(const Message &aMessage, bool anIsRaw);
}

#endif
