// SPDX-License-Identifier: MIT

#ifndef DISPLAY_SCREEN_HPP
#define DISPLAY_SCREEN_HPP

// What the display says. No Zephyr and no hardware.

#include "machine/machine.hpp"
#include "service/networkstatus.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace Spindle
{
	// A copy of everything that the display needs.
	struct View
	{
		static constexpr std::size_t maxNoticeLength{12U};

		std::int32_t mySpeed{0};
		std::int32_t mySelectedSpeed{0};
		std::int16_t mySpeedPercent{0};
		std::int16_t myJogPercent{0};
		std::uint16_t myDetail{0U}; // see Machine::GetDetail
		State myState{State::Interlocked};
		Advice myAdvice{Advice::None};
		bool myIsConnected{false};
		bool myIsReversed{false};
		bool myIsManual{false}; // the console has the controls
		std::array<char, maxNoticeLength + 1U> myNotice{}; // shown instead of the last line, unless empty
		std::optional<NetworkStatus> myNetwork{};		   // shown instead of everything else
	};

	[[nodiscard]] bool operator==(const View &aView, const View &anOther);
	[[nodiscard]] View MakeView(const Machine &aMachine, const DriveStatus &aStatus);

	// Three lines of text, each ending in a 0. The sizes fit a 128x64 display with
	// characters 15 pixels wide on the first two lines, and 10 on the last.
	struct Screen
	{
		static constexpr std::size_t largeLength{8U};
		static constexpr std::size_t smallLength{12U};

		std::array<char, largeLength + 1U> myTitle{};
		std::array<char, largeLength + 1U> myValue{};
		std::array<char, smallLength + 1U> myFooter{};
	};

	[[nodiscard]] Screen Compose(const View &aView);
}

#endif
