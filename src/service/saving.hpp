// SPDX-License-Identifier: MIT

#ifndef SERVICE_SAVING_HPP
#define SERVICE_SAVING_HPP

// Gives the drive new parameters, for the console and the web page. No Zephyr and no
// hardware. All of these write an explanation, and return false if it didn't work.

#include "control/changes.hpp"
#include "service/commands.hpp"
#include "service/sink.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace Spindle
{
	// A line such as "75,3000" for each parameter.
	[[nodiscard]] std::optional<Changes> ParseChanges(std::string_view aText);

	// Looks up what the drive has now, and hands the control thread what is different. That
	// keeps it until the drive has everything, so nobody has to wait for it.
	[[nodiscard]] bool SaveParameters(const Changes &someChanges, Backend &aBackend, Sink &aSink);

	// What to do with changes that the drive didn't take.
	enum class Way : std::uint8_t
	{
		Retry,
		Undo, // back to what the drive had before
		Keep  // what the drive has now
	};
	[[nodiscard]] bool FinishChanges(Way aWay, Backend &aBackend, Sink &aSink);

	// A line such as "Pr075 3000 5000" for each: first the config, then the drive.
	[[nodiscard]] bool ShowChanges(Backend &aBackend, Sink &aSink);
}

#endif
