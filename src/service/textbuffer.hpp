// SPDX-License-Identifier: MIT

#ifndef SERVICE_TEXTBUFFER_HPP
#define SERVICE_TEXTBUFFER_HPP

#include "service/sink.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string_view>

namespace Spindle
{
	// Collects text. What doesn't fit is lost.
	template <std::size_t Size>
	class TextBuffer final : public Sink
	{
	public:
		void Write(std::string_view aText) override
		{
			const std::size_t space{static_cast<std::size_t>(std::distance(myEnd, myText.end()))};
			const std::string_view part{aText.substr(0U, space)};
			myEnd = std::copy(part.begin(), part.end(), myEnd);
			myIsFull = myIsFull || (part.size() < aText.size());
		}

		void Clear()
		{
			myEnd = myText.begin();
			myIsFull = false;
		}

		[[nodiscard]] std::string_view GetText() const &
		{
			return std::string_view{myText.data(), static_cast<std::size_t>(std::distance(myText.begin(), static_cast<ConstIterator>(myEnd)))};
		}
		[[nodiscard]] std::string_view GetText() const && = delete;
		[[nodiscard]] bool IsFull() const { return myIsFull; }

	private:
		using Text = std::array<char, Size>;
		using ConstIterator = typename Text::const_iterator;

		Text myText{};
		typename Text::iterator myEnd{myText.begin()}; // of what has been written
		bool myIsFull{false};
	};
}

#endif
