// SPDX-License-Identifier: MIT

#ifndef SERVICE_PREFERENCES_HPP
#define SERVICE_PREFERENCES_HPP

// What users set on the web page, and the panel keeps in its flash. No Zephyr and no
// hardware.

#include "service/gears.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace Spindle
{
	// Texts end in a 0.
	struct Preferences
	{
		static constexpr std::size_t maxNetworkLength{32U};
		static constexpr std::size_t maxPasswordLength{63U};
		static constexpr std::size_t minPasswordLength{8U}; // WPA2 needs that many too
		static const std::string_view defaultPassword;

		using Network = std::array<char, maxNetworkLength + 1U>;
		using Password = std::array<char, maxPasswordLength + 1U>;

		Preferences();

		Gears myGears;
		Network myNetwork{}; // empty: be an access point
		Password myNetworkPassword{};
		Password myAccessPointPassword{};
		Password myPagePassword{};
	};

	// Both return false, and change nothing, if the text isn't allowed.
	[[nodiscard]] bool SetNetwork(Preferences &somePreferences, std::string_view aName, std::string_view aPassword);
	[[nodiscard]] bool SetPassword(Preferences::Password &aPassword, std::string_view aText);

	[[nodiscard]] bool IsPassword(const Preferences::Password &aPassword, std::string_view aText);
}

#endif
