// SPDX-License-Identifier: MIT

#ifndef SERVICE_GEARS_HPP
#define SERVICE_GEARS_HPP

// The gears between the motor and the spindle. They only change the speeds that people
// see, never what the motor does. No Zephyr and no hardware.

#include "display/screen.hpp"
#include "service/sink.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace Spindle
{
	// The output turns this often...
	struct Ratio
	{
		static constexpr std::uint16_t maxTurns{1000U};

		std::uint16_t myOutputTurns{1U};
		std::uint16_t myInputTurns{1U}; // ...for this many turns of the input
	};

	struct Gear
	{
		static constexpr std::size_t maxNameLength{8U};

		std::array<char, maxNameLength + 1U> myName{}; // ends in a 0
		Ratio myRatio{};
	};

	struct Gears
	{
		static constexpr std::size_t maxCount{8U};

		Ratio myReduction{}; // always there, such as a belt
		std::array<Gear, maxCount> myGears{};
		std::uint8_t myCount{0U}; // 0: no gearbox
		std::uint8_t mySelected{0U};
	};

	[[nodiscard]] bool operator==(const Gears &someGears, const Gears &someOthers);
	[[nodiscard]] bool IsValid(const Gears &someGears);
	[[nodiscard]] std::int32_t ToSpindleSpeed(const Gears &someGears, std::int32_t aMotorSpeed);

	// Changes the view's speeds from the motor's to the spindle's.
	void ApplyGears(const Gears &someGears, View &aView);

	// As text: "3,5,SELECTED" for the reduction and the selected gear, then a line such as
	// "Low,1,4" for each gear.
	void WriteGears(const Gears &someGears, Sink &aSink);
	[[nodiscard]] std::optional<Gears> ParseGears(std::string_view aText);

	// The buttons for the next and the previous gear. After the last comes the first.
	class GearButtons
	{
	public:
		// Returns true if it selected another gear.
		[[nodiscard]] bool Update(bool anIsNextPressed, bool anIsPreviousPressed, Gears &someGears);

	private:
		// Buttons already pressed at power-up don't count.
		bool myWasNextPressed{true};
		bool myWasPreviousPressed{true};
	};
}

#endif
