// SPDX-License-Identifier: MIT

#include "service/gears.hpp"

#include "service/words.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <string>
#include <tuple>

namespace Spindle
{
	namespace
	{
		bool IsRatioValid(const Ratio &aRatio)
		{
			const std::uint32_t output{static_cast<std::uint32_t>(aRatio.myOutputTurns)};
			const std::uint32_t input{static_cast<std::uint32_t>(aRatio.myInputTurns)};
			constexpr std::uint32_t max{static_cast<std::uint32_t>(Ratio::maxTurns)};
			return (output >= 1U) && (output <= max) && (input >= 1U) && (input <= max);
		}

		bool IsSame(const Ratio &aRatio, const Ratio &anOther)
		{
			return std::tie(aRatio.myOutputTurns, aRatio.myInputTurns) == std::tie(anOther.myOutputTurns, anOther.myInputTurns);
		}

		// The display only has these characters, and a comma ends the name in the text.
		bool IsNameCharacter(char aCharacter)
		{
			using Traits = std::char_traits<char>;
			return !Traits::lt(aCharacter, ' ') && !Traits::lt('~', aCharacter) && !Traits::eq(aCharacter, ',');
		}

		bool IsNameValid(const Gear &aGear)
		{
			const auto end{std::find(aGear.myName.begin(), aGear.myName.end(), '\0')};
			return (end != aGear.myName.begin()) && (end != aGear.myName.end()) && std::all_of(aGear.myName.begin(), end, IsNameCharacter);
		}

		// Returns more than any valid value if it isn't a number.
		std::uint16_t TakeNumber(std::string_view &aRest)
		{
			constexpr std::uint32_t invalid{65535U};
			const std::string_view word{TakeUntil(aRest, ',')};
			std::uint32_t value{0U};
			const std::from_chars_result result{std::from_chars(word.begin(), word.end(), value)};
			const bool isValid{(result.ec == std::errc{}) && (result.ptr == word.end()) && (value < invalid)};
			return static_cast<std::uint16_t>(isValid ? value : invalid);
		}

		// The end of the gears that exist.
		auto GetEnd(const Gears &someGears) { return std::next(someGears.myGears.begin(), static_cast<std::ptrdiff_t>(someGears.myCount)); }

		void WriteRatio(const Ratio &aRatio, Sink &aSink)
		{
			WriteNumber(aSink, static_cast<std::int32_t>(aRatio.myOutputTurns));
			aSink.Write(",");
			WriteNumber(aSink, static_cast<std::int32_t>(aRatio.myInputTurns));
		}
	}

	bool operator==(const Gears &someGears, const Gears &someOthers)
	{
		// What comes after the last gear doesn't count.
		return IsSame(someGears.myReduction, someOthers.myReduction) &&
			   (std::tie(someGears.myCount, someGears.mySelected) == std::tie(someOthers.myCount, someOthers.mySelected)) &&
			   std::equal(someGears.myGears.begin(), GetEnd(someGears), someOthers.myGears.begin(), [](const Gear &aGear, const Gear &anOther)
						  { return (aGear.myName == anOther.myName) && IsSame(aGear.myRatio, anOther.myRatio); });
	}

	bool IsValid(const Gears &someGears)
	{
		constexpr std::uint32_t maxCount{static_cast<std::uint32_t>(Gears::maxCount)};
		const std::uint32_t count{static_cast<std::uint32_t>(someGears.myCount)};
		const std::uint32_t selected{static_cast<std::uint32_t>(someGears.mySelected)};
		return IsRatioValid(someGears.myReduction) && (count <= maxCount) && ((selected < count) || ((selected == 0U) && (count == 0U))) &&
			   std::all_of(someGears.myGears.begin(), GetEnd(someGears), [](const Gear &aGear)
						   { return IsNameValid(aGear) && IsRatioValid(aGear.myRatio); });
	}

	std::int32_t ToSpindleSpeed(const Gears &someGears, std::int32_t aMotorSpeed)
	{
		constexpr std::uint64_t maxSpeed{999999U};
		const bool isNegative{aMotorSpeed < 0};
		const std::int64_t signedSpeed{static_cast<std::int64_t>(aMotorSpeed)};
		const std::uint64_t magnitude{static_cast<std::uint64_t>(isNegative ? -signedSpeed : signedSpeed)};
		const std::uint64_t motorSpeed{(magnitude < maxSpeed) ? magnitude : maxSpeed};

		const bool hasGears{static_cast<std::uint32_t>(someGears.myCount) > 0U};
		const Ratio gear{hasGears ? someGears.myGears[static_cast<std::size_t>(someGears.mySelected)].myRatio : Ratio{}};
		const std::uint32_t output{static_cast<std::uint32_t>(someGears.myReduction.myOutputTurns) * static_cast<std::uint32_t>(gear.myOutputTurns)};
		const std::uint32_t input{static_cast<std::uint32_t>(someGears.myReduction.myInputTurns) * static_cast<std::uint32_t>(gear.myInputTurns)};
		// Valid gears stay within these limits.
		constexpr std::uint32_t maxTurns{1000000U};
		static_assert(maxTurns == (static_cast<std::uint32_t>(Ratio::maxTurns) * static_cast<std::uint32_t>(Ratio::maxTurns)));
		const std::uint32_t multiplier{(output < maxTurns) ? output : maxTurns};
		const std::uint32_t divisor{(input < maxTurns) ? input : maxTurns};
		const std::uint64_t product{motorSpeed * static_cast<std::uint64_t>(multiplier)};
		const std::uint64_t half{static_cast<std::uint64_t>(divisor / 2U)};
		const std::uint64_t rounded{(product + half) / static_cast<std::uint64_t>(divisor)};
		const std::int32_t speed{static_cast<std::int32_t>((rounded < maxSpeed) ? rounded : maxSpeed)};
		return isNegative ? -speed : speed;
	}

	void ApplyGears(const Gears &someGears, View &aView)
	{
		aView.mySpeed = ToSpindleSpeed(someGears, aView.mySpeed);
		aView.mySelectedSpeed = ToSpindleSpeed(someGears, aView.mySelectedSpeed);
	}

	void WriteGears(const Gears &someGears, Sink &aSink)
	{
		WriteRatio(someGears.myReduction, aSink);
		aSink.Write(",");
		WriteNumber(aSink, static_cast<std::int32_t>(someGears.mySelected));
		aSink.Write("\n");
		static_cast<void>(std::for_each(someGears.myGears.begin(), GetEnd(someGears), [&aSink](const Gear &aGear)
										{
			aSink.Write(std::string_view{aGear.myName.data()});
			aSink.Write(",");
			WriteRatio(aGear.myRatio, aSink);
			aSink.Write("\n"); }));
	}

	std::optional<Gears> ParseGears(std::string_view aText)
	{
		Gears gears;
		std::string_view rest{aText};
		std::string_view line{TakeUntil(rest, '\n')};
		gears.myReduction.myOutputTurns = TakeNumber(line);
		gears.myReduction.myInputTurns = TakeNumber(line);
		const std::uint32_t selected{static_cast<std::uint32_t>(TakeNumber(line))};
		bool isValid{line.empty() && (selected < static_cast<std::uint32_t>(Gears::maxCount))};
		gears.mySelected = static_cast<std::uint8_t>(isValid ? selected : 0U);
		std::size_t count{0U};
		while (isValid && !rest.empty())
		{
			line = TakeUntil(rest, '\n');
			const std::string_view name{TakeUntil(line, ',')};
			isValid = (name.size() <= Gear::maxNameLength) && (count < Gears::maxCount);
			if (isValid && (count < Gears::maxCount))
			{
				Gear &gear{gears.myGears[count]};
				static_cast<void>(std::copy(name.begin(), name.end(), gear.myName.begin()));
				gear.myRatio.myOutputTurns = TakeNumber(line);
				gear.myRatio.myInputTurns = TakeNumber(line);
				isValid = line.empty();
				++count;
			}
		}
		gears.myCount = static_cast<std::uint8_t>(count);
		return (isValid && IsValid(gears)) ? std::optional<Gears>{gears} : std::nullopt;
	}

	bool GearButtons::Update(bool anIsNextPressed, bool anIsPreviousPressed, Gears &someGears)
	{
		const std::uint32_t count{static_cast<std::uint32_t>(someGears.myCount)};
		const std::uint32_t selected{static_cast<std::uint32_t>(someGears.mySelected)};
		const bool isNext{anIsNextPressed && !myWasNextPressed && (count > 1U)};
		const bool isPrevious{anIsPreviousPressed && !myWasPreviousPressed && (count > 1U)};
		myWasNextPressed = anIsNextPressed;
		myWasPreviousPressed = anIsPreviousPressed;
		if (isNext)
		{
			someGears.mySelected = static_cast<std::uint8_t>((selected + 1U) % count);
		}
		else if (isPrevious)
		{
			const std::uint32_t last{(count > 0U) ? (count - 1U) : 0U};
			someGears.mySelected = static_cast<std::uint8_t>((selected > 0U) ? (selected - 1U) : last);
		}
		else
		{
			// No new press.
		}
		return isNext || isPrevious;
	}
}
