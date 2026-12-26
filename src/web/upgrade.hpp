// SPDX-License-Identifier: MIT

#ifndef WEB_UPGRADE_HPP
#define WEB_UPGRADE_HPP

// Puts a new firmware where the bootloader finds it. The bootloader checks that it
// is complete and undamaged, and starts it once. If it isn't confirmed, the next restart
// goes back to the old one. It isn't signed, so that anyone can install their own.
// Without the bootloader, as on native_sim, everything here fails.

#include <cstdint>
#include <string_view>

namespace Spindle
{
	// Writing to the flash stops the whole program for a moment. Don't do it while the
	// motor is in use.
	class Upgrade
	{
	public:
		// The parts must come in order. Position 0 starts again.
		[[nodiscard]] bool Write(std::uint32_t aPosition, std::string_view someBytes);

		// Returns false if it isn't a complete firmware. Otherwise it starts after a restart.
		[[nodiscard]] bool Finish();

		// Keeps the firmware that is running. Does nothing if that has been done.
		static void Confirm();

	private:
		std::uint32_t myPosition{0U};
		bool myIsOpen{false};
	};
}

#endif
