// SPDX-License-Identifier: MIT

#ifndef WEB_LOGSTORE_HPP
#define WEB_LOGSTORE_HPP

// Keeps the end of the log, for the web page. Everything that is logged ends up here.

#include "service/sink.hpp"

#include <cstdint>

namespace Spindle
{
	// Writes what was logged after this position, but not more than fits in one answer.
	// Position 0 is the oldest text still there. Returns the position after it.
	[[nodiscard]] std::uint32_t ReadLog(std::uint32_t aPosition, Sink &aSink);
}

#endif
