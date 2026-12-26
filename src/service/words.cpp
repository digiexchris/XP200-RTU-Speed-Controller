// SPDX-License-Identifier: MIT

#include "service/words.hpp"

#include <charconv>
#include <cstddef>
#include <system_error>

namespace Spindle
{
	std::string_view TakeUntil(std::string_view &aRest, char aSeparator)
	{
		const std::string_view text{aRest};
		const std::size_t end{text.find(aSeparator)};
		if (end == std::string_view::npos)
		{
			aRest = std::string_view{};
			return text;
		}
		aRest.remove_prefix(end);
		aRest.remove_prefix(1U);
		return text.substr(0U, end);
	}

	std::optional<std::int32_t> ParseNumber(std::string_view aWord, std::int32_t aMin, std::int32_t aMax)
	{
		constexpr std::int32_t decimal{10};
		constexpr std::int32_t hexadecimal{16};
		constexpr std::string_view prefix{"0x"};
		const bool isHex{aWord.substr(0U, prefix.size()) == prefix};
		const std::string_view digits{isHex ? aWord.substr(prefix.size()) : aWord};
		std::int32_t value{0};
		const std::from_chars_result result{std::from_chars(digits.begin(), digits.end(), value, static_cast<int>(isHex ? hexadecimal : decimal))};
		const bool isValid{(result.ec == std::errc{}) && (result.ptr == digits.end()) && (value >= aMin) && (value <= aMax)};
		return isValid ? std::optional<std::int32_t>{value} : std::nullopt;
	}
}
