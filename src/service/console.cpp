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

		int Execute(const shell *aShell, std::size_t aCount, char **someWords)
		{
			ShellSink sink{aShell};
			if (theBackend == nullptr)
			{
				sink.Write("Not ready yet\n");
				return -ENODEV;
			}
			theShell = aShell;
			theIsUsed = true;
			const std::string_view line{(aCount > 1U) ? someWords[1] : "help"};
			const bool isDone{RunCommand(line, Origin::Console, *theBackend, sink)};
			// Some commands take long.
			theIsUsed = true;
			return isDone ? 0 : -EINVAL;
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
SHELL_CMD_ARG_REGISTER(drive, NULL, "The servo drive. Try: drive help", Spindle::Execute, 1, SHELL_OPT_ARG_RAW);
