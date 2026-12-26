// SPDX-License-Identifier: MIT

#ifndef WEB_PREFERENCESTORE_HPP
#define WEB_PREFERENCESTORE_HPP

// Keeps the preferences in flash.

#include "service/preferences.hpp"

namespace Spindle
{
	// What isn't stored, or isn't valid, has its default.
	[[nodiscard]] Preferences LoadPreferences();

	// Writing to the flash stops the whole program for a moment. Don't do it while the
	// motor is in use. Returns false if not everything could be stored.
	[[nodiscard]] bool StorePreferences(const Preferences &somePreferences);
}

#endif
