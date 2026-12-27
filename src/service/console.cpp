// SPDX-License-Identifier: MIT

#include "service/console.hpp"

#include "service/sink.hpp"

#include <zephyr/shell/shell.h>

#include <atomic>
#include <cerrno>
#include <cstdint>

namespace Spindle
{
	namespace
	{
		Backend *theBackend{nullptr};
		std::atomic<const shell *> theShell{nullptr}; // the last one that was used
		std::atomic<bool> theIsUsed{false};
		std::uint16_t theLastLength{0U};

		class ShellSink final : public Sink
		{
		public:
			explicit ShellSink(const shell *aShell) noexcept
				: Sink{}, myShell{aShell}
			{
			}

			void Write(std::string_view aText) override
			{
				shell_fprintf_normal(myShell, "%.*s", static_cast<int>(aText.size()), aText.data());
			}

		private:
			const shell *myShell;
		};

		int Execute(const shell *aShell, std::string_view aLine)
		{
			ShellSink sink{aShell};
			if (theBackend == nullptr)
			{
				sink.Write("Not ready yet\n");
				return -ENODEV;
			}
			theShell = aShell;
			theIsUsed = true;
			const bool isDone{RunCommand(aLine, Origin::Console, *theBackend, sink)};
			// Some commands take long.
			theIsUsed = true;
			return isDone ? 0 : -EINVAL;
		}

		int ExecuteDrive(const shell *aShell, std::size_t aCount, char **someWords)
		{
			return Execute(aShell, std::string_view{(aCount > 1U) ? someWords[1] : "help"});
		}

		int ExecuteStatus(const shell *aShell, std::size_t, char **)
		{
			return Execute(aShell, "status");
		}
	}

	void StartConsole(Backend &aBackend) { theBackend = &aBackend; }

	bool IsConsoleActive()
	{
		const shell *const used{theShell.load()};
		// Zephyr has no function for this: how much of a command someone has typed.
		const std::uint16_t length{(used != nullptr) ? used->ctx->cmd_buff_len : theLastLength};
		const bool isTyping{static_cast<std::uint32_t>(length) != static_cast<std::uint32_t>(theLastLength)};
		theLastLength = length;
		return theIsUsed.exchange(false) || isTyping;
	}
}

// Everything after "drive" arrives as one word.
SHELL_CMD_ARG_REGISTER(drive, NULL, "The servo drive. Try: drive help", Spindle::ExecuteDrive, 1, SHELL_OPT_ARG_RAW);
SHELL_CMD_ARG_REGISTER(status, NULL, "The network, the switch and buttons, and the drive", Spindle::ExecuteStatus, 1, 0);
