// SPDX-License-Identifier: MIT

#ifndef SERVICE_COMMANDS_HPP
#define SERVICE_COMMANDS_HPP

// The debug commands, the same for the USB console and the web page. No Zephyr and no
// hardware.

#include "control/changes.hpp"
#include "control/message.hpp"
#include "display/screen.hpp"
#include "panel/panel.hpp"
#include "service/gears.hpp"
#include "service/networkstatus.hpp"
#include "service/parameters.hpp"
#include "service/sink.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace Spindle
{
	// What the control thread last saw and did.
	struct Snapshot
	{
		Pins myPins{};
		View myView;
		std::uint32_t myLongestPassMs{0U}; // since power-up
		Gears myGears;
		NetworkStatus myNetwork;
		bool myIsRestartNeeded{false}; // of the drive, for its new parameters
	};

	enum class Answer : std::uint8_t
	{
		Reply, // which may be a refusal
		NoReply,
		NeedsRaw, // manual raw mode
		Forbidden
	};

	// What someone can ask of the control thread.
	enum class Order : std::uint8_t
	{
		StartSetup,
		StopSetup,
		StartManual,
		StartRaw,
		StopManual,
		Run,			// the value is the speed in percent, negative for reverse
		ForgetChanges,	// that the drive didn't take
		ConfirmRestart // someone switched the drive off and on
	};

	// What the commands need from the rest of the program. The calls may wait.
	class Backend
	{
	public:
		Backend() = default;
		Backend(const Backend &) = delete;
		Backend(Backend &&) = delete;
		Backend &operator=(const Backend &) = delete;
		Backend &operator=(Backend &&) = delete;

		// Sends the message to the drive and replaces it by the reply.
		[[nodiscard]] virtual Answer Ask(Message &aMessage, std::uint32_t &aTimeUs) = 0;
		// These return false if that isn't possible now.
		[[nodiscard]] virtual bool Give(Order anOrder, std::int16_t aValue) = 0;
		// Gives the drive new parameters. Only in setup mode, or after a failure.
		[[nodiscard]] virtual bool Save(const Changes &someChanges) = 0;

		// The last ones. They may still be pending.
		[[nodiscard]] virtual Changes GetChanges() = 0;
		[[nodiscard]] virtual Snapshot GetSnapshot() = 0;

	protected:
		~Backend() = default; // never deleted through this class
	};

	enum class Origin : std::uint8_t
	{
		Console,
		Page,	// what a web page may do, once the password isn't the default any more
		NewPage // before that: only commands that don't change anything
	};

	// Returns false if the command doesn't exist, isn't allowed or failed. The text says why.
	[[nodiscard]] bool RunCommand(std::string_view aLine, Origin anOrigin, Backend &aBackend, Sink &aSink);
}

#endif
