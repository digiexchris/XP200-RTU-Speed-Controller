// SPDX-License-Identifier: MIT

#ifndef SERVICE_WORDS_HPP
#define SERVICE_WORDS_HPP

#include <cstdint>
#include <optional>
#include <string_view>

namespace Spindle
{
	// Takes the text up to the separator, and removes both from the rest.
	[[nodiscard]] std::string_view TakeUntil(std::string_view &aRest, char aSeparator);

	// A decimal number, or a hexadecimal one after 0x.
	[[nodiscard]] std::optional<std::int32_t> ParseNumber(std::string_view aWord, std::int32_t aMin, std::int32_t aMax);
}

#endif
