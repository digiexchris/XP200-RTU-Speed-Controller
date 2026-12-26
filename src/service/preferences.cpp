// SPDX-License-Identifier: MIT

#include "service/preferences.hpp"

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <string>

namespace Spindle
{
	namespace
	{
		// Network names may be in any language, but have no control characters.
		bool IsText(std::string_view aText)
		{
			using Traits = std::char_traits<char>; // compares characters as unsigned ones
			return std::none_of(aText.begin(), aText.end(), [](char aCharacter)
								{ return Traits::lt(aCharacter, ' ') || Traits::eq(aCharacter, '\x7F'); });
		}

		bool IsPasswordAllowed(std::string_view aText)
		{
			return (aText.size() >= Preferences::minPasswordLength) && (aText.size() <= Preferences::maxPasswordLength) && IsText(aText);
		}

		// The text must be shorter than the array.
		template <std::size_t Size>
		void Copy(std::string_view aText, std::array<char, Size> &anArray)
		{
			anArray.fill('\0');
			static_cast<void>(std::copy(aText.begin(), aText.end(), anArray.begin()));
		}
	}

	const std::string_view Preferences::defaultPassword{"xp200-panel"};

	Preferences::Preferences()
	{
		Copy(defaultPassword, myAccessPointPassword);
		Copy(defaultPassword, myPagePassword);
	}

	bool SetNetwork(Preferences &somePreferences, std::string_view aName, std::string_view aPassword)
	{
		const bool isAllowed{(aName.size() <= Preferences::maxNetworkLength) && IsText(aName) && (aPassword.empty() || IsPasswordAllowed(aPassword))};
		if (isAllowed)
		{
			Copy(aName, somePreferences.myNetwork);
			Copy(aPassword, somePreferences.myNetworkPassword);
		}
		return isAllowed;
	}

	bool SetPassword(Preferences::Password &aPassword, std::string_view aText)
	{
		const bool isAllowed{IsPasswordAllowed(aText)};
		if (isAllowed)
		{
			Copy(aText, aPassword);
		}
		return isAllowed;
	}

	bool IsPassword(const Preferences::Password &aPassword, std::string_view aText)
	{
		if (!IsPasswordAllowed(aText))
		{
			return false;
		}
		// Takes equally long wherever the first difference is.
		Preferences::Password other{};
		Copy(aText, other);
		constexpr std::uint32_t none{0U};
		const std::uint32_t differences{std::inner_product(
			other.begin(), other.end(), aPassword.begin(), none,
			[](std::uint32_t aSum, std::uint32_t aDifference) -> std::uint32_t
			{ return aSum | aDifference; },
			[](char aCharacter, char anOther) -> std::uint32_t
			{ return std::char_traits<char>::eq(aCharacter, anOther) ? 0U : 1U; })};
		return differences == none;
	}
}
