// SPDX-License-Identifier: MIT

#ifndef SERVICE_CONSOLE_HPP
#define SERVICE_CONSOLE_HPP

#include "service/commands.hpp"

namespace Spindle
{
	// Makes the commands available in Zephyr's shell, such as "drive status". The backend
	// must exist for as long as the program runs.
	void StartConsole(Backend &aBackend);

	// Whether someone typed anything since the last time. Only call it from one thread. Before the first "drive" command,
	// nobody needs to know.
	[[nodiscard]] bool IsConsoleActive();
}

#endif
