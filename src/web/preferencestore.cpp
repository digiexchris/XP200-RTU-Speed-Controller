// SPDX-License-Identifier: MIT

#include "web/preferencestore.hpp"

#include "service/textbuffer.hpp"

#include <zephyr/settings/settings.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace Spindle
{
	namespace
	{
		constexpr const char *networkKey{"panel/network"};
		constexpr const char *networkPasswordKey{"panel/networkPassword"};
		constexpr const char *accessPointPasswordKey{"panel/apPassword"};
		constexpr const char *pagePasswordKey{"panel/pagePassword"};
		constexpr const char *gearsKey{"panel/gears"};
		constexpr std::size_t gearsSize{256U}; // more than the longest text
		using Text = std::array<char, gearsSize>;

		bool IsReady()
		{
			// Does nothing if it has already been done.
			return settings_subsys_init() == 0;
		}

		std::string_view Load(const char *aKey, Text &aBuffer)
		{
			const ssize_t size{settings_load_one(aKey, aBuffer.data(), aBuffer.size())};
			const std::size_t count{(size > 0) ? static_cast<std::size_t>(size) : static_cast<std::size_t>(0U)};
			return std::string_view{aBuffer.data(), std::min(count, aBuffer.size())};
		}

		// Doesn't wear the flash if nothing changes.
		bool Store(const char *aKey, std::string_view aText)
		{
			Text buffer{};
			return (Load(aKey, buffer) == aText) || (settings_save_one(aKey, aText.data(), aText.size()) == 0);
		}
	}

	Preferences LoadPreferences()
	{
		Preferences preferences{};
		if (IsReady())
		{
			Text name{};
			Text text{};
			const std::string_view networkName{Load(networkKey, name)};
			if (!SetNetwork(preferences, networkName, Load(networkPasswordKey, text)))
			{
				// Not stored or not allowed, so it stays as it is. The same goes for the next two.
			}
			if (!SetPassword(preferences.myAccessPointPassword, Load(accessPointPasswordKey, text)))
			{
				// The default one.
			}
			if (!SetPassword(preferences.myPagePassword, Load(pagePasswordKey, text)))
			{
				// The default one.
			}
			const Gears none;
			preferences.myGears = ParseGears(Load(gearsKey, text)).value_or(none);
		}
		return preferences;
	}

	bool StorePreferences(const Preferences &somePreferences)
	{
		TextBuffer<gearsSize> gears;
		WriteGears(somePreferences.myGears, gears);
		return IsReady() && Store(networkKey, std::string_view{somePreferences.myNetwork.data()}) &&
			   Store(networkPasswordKey, std::string_view{somePreferences.myNetworkPassword.data()}) &&
			   Store(accessPointPasswordKey, std::string_view{somePreferences.myAccessPointPassword.data()}) &&
			   Store(pagePasswordKey, std::string_view{somePreferences.myPagePassword.data()}) &&
			   Store(gearsKey, gears.GetText());
	}
}
