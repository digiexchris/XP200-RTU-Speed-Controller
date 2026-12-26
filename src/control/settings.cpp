// SPDX-License-Identifier: MIT

#include "control/settings.hpp"

#include <algorithm>
#include <array>

namespace Spindle
{
	namespace
	{
		struct Range
		{
			std::uint16_t myFirst;
			std::uint16_t myLast;
		};

		struct Setting
		{
			std::int16_t myValue;
			std::uint16_t myParameter;
		};

		// The drive's inputs DI2 to DI6. DI1 is the e-stop's.
		constexpr std::uint32_t firstOtherInput{101U};
		constexpr std::uint32_t lastOtherInput{105U};
		constexpr std::int32_t enableFunction{1}; // SON; negative: inverted
	}

	bool IsWritable(std::uint16_t aParameter)
	{
		// From the manual's parameter list, without Pr001 and Pr003, which are fixed.
		constexpr std::array<Range, 22U> ranges{{{0U, 0U}, {2U, 2U}, {4U, 7U}, {9U, 9U}, {19U, 19U}, {21U, 22U}, {25U, 26U}, {29U, 40U}, {46U, 57U}, {60U, 61U}, {63U, 72U}, {75U, 84U}, {97U, 105U}, {108U, 111U}, {120U, 125U}, {136U, 148U}, {150U, 162U}, {164U, 169U}, {181U, 183U}, {201U, 201U}, {204U, 204U}, {207U, 207U}}};
		const std::uint32_t parameter{static_cast<std::uint32_t>(aParameter)};
		return std::any_of(ranges.begin(), ranges.end(), [parameter](const Range &aRange)
						   { return (parameter >= static_cast<std::uint32_t>(aRange.myFirst)) && (parameter <= static_cast<std::uint32_t>(aRange.myLast)); });
	}

	bool IsControlled(std::uint16_t aParameter)
	{
		constexpr std::array<std::uint32_t, 3U> parameters{98U, 121U, 137U};
		const std::uint32_t parameter{static_cast<std::uint32_t>(aParameter)};
		return std::any_of(parameters.begin(), parameters.end(), [parameter](std::uint32_t anOther)
						   { return anOther == parameter; });
	}

	bool IsSafe(std::uint16_t aParameter, std::int16_t aValue)
	{
		// The same as in the README.
		constexpr std::array<Setting, 12U> settings{{{1, 4U}, {1, 25U}, {-15, 100U}, {0, 120U}, {0, 122U}, {0, 123U}, {0, 124U}, {0, 136U}, {0, 164U}, {1, 181U}, {2, 182U}, {1, 183U}}};
		const std::uint32_t parameter{static_cast<std::uint32_t>(aParameter)};
		const std::int32_t value{static_cast<std::int32_t>(aValue)};
		const bool isOtherInput{(parameter >= firstOtherInput) && (parameter <= lastOtherInput)};
		const bool isEnable{(value == enableFunction) || (value == -enableFunction)};
		const bool isWrong{std::any_of(settings.begin(), settings.end(), [parameter, value](const Setting &aSetting)
									   { return (static_cast<std::uint32_t>(aSetting.myParameter) == parameter) && (static_cast<std::int32_t>(aSetting.myValue) != value); })};
		return !isWrong && !(isOtherInput && isEnable);
	}

	bool NeedsRestart(std::uint16_t aParameter)
	{
		constexpr std::array<std::uint32_t, 6U> parameters{4U, 38U, 39U, 181U, 182U, 183U};
		const std::uint32_t parameter{static_cast<std::uint32_t>(aParameter)};
		return std::any_of(parameters.begin(), parameters.end(), [parameter](std::uint32_t anOther)
						   { return anOther == parameter; });
	}
}
