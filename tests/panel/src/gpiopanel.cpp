// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "fakes.h"
#include "panel/gpiopanel.hpp"

#include <initializer_list>

using Spindle::GpioPanel;
using Spindle::Pins;

namespace
{
	constexpr std::uint32_t eStop{BIT(4)};
	constexpr std::uint32_t forward{BIT(5)};
	constexpr std::uint32_t reverse{BIT(6)};
	constexpr std::uint32_t jogForward{BIT(7)};
	constexpr std::uint32_t previousGear{BIT(10)};
	constexpr std::uint32_t nextGear{BIT(11)};
	constexpr std::uint32_t hold{BIT(14)};
	constexpr std::uint32_t jogReverse{BIT(15)};
	constexpr std::uint32_t alarmClear{BIT(21)};
	constexpr std::uint32_t allPins{eStop | forward | reverse | jogForward | hold | jogReverse | alarmClear | previousGear | nextGear};

	void Reset(void *)
	{
		// Every contact open, except for the e-stop's normally-closed one.
		fake_levels = ~eStop;
		fake_pulled_up_inputs = 0;
		fake_is_gpio_failing = false;
		fake_encoder_count = 0;
		fake_is_encoder_failing = false;
	}

	std::uint32_t GetClosed(const Pins &somePins)
	{
		return (somePins.myIsForwardClosed ? forward : 0U) | (somePins.myIsReverseClosed ? reverse : 0U) |
			   (somePins.myIsJogForwardClosed ? jogForward : 0U) | (somePins.myIsJogReverseClosed ? jogReverse : 0U) |
			   (somePins.myIsHoldClosed ? hold : 0U) | (somePins.myIsAlarmClearClosed ? alarmClear : 0U) |
			   (somePins.myIsNextGearClosed ? nextGear : 0U) | (somePins.myIsPreviousGearClosed ? previousGear : 0U);
	}
}

ZTEST(gpio_panel, test_every_pin_is_a_pulled_up_input)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	zassert_equal(fake_pulled_up_inputs, allPins);
}

ZTEST(gpio_panel, test_estop_opens_when_pressed_or_broken)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	zassert_false(panel.Read().myIsEStopOpen);
	fake_levels |= eStop;
	zassert_true(panel.Read().myIsEStopOpen);
}

ZTEST(gpio_panel, test_each_contact)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	zassert_equal(GetClosed(panel.Read()), 0);
	for (const std::uint32_t pin : {forward, reverse, jogForward, jogReverse, hold, alarmClear, nextGear, previousGear})
	{
		fake_levels = ~(eStop | pin);
		zassert_equal(GetClosed(panel.Read()), pin);
	}
}

ZTEST(gpio_panel, test_estop_is_pressed_before_init)
{
	GpioPanel panel{};
	zassert_true(panel.Read().myIsEStopOpen);
}

ZTEST(gpio_panel, test_estop_is_pressed_if_init_failed)
{
	GpioPanel panel{};
	fake_is_gpio_failing = true;
	zassert_false(panel.Init());
	fake_is_gpio_failing = false;
	zassert_true(panel.Read().myIsEStopOpen);
	zassert_true(panel.Init(), "can be tried again");
	zassert_false(panel.Read().myIsEStopOpen);
}

ZTEST(gpio_panel, test_estop_is_pressed_if_a_pin_cannot_be_read)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	fake_is_gpio_failing = true;
	zassert_true(panel.Read().myIsEStopOpen);
	fake_is_gpio_failing = false;
	zassert_false(panel.Read().myIsEStopOpen);
}

ZTEST(gpio_panel, test_encoder)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	fake_encoder_count = -42;
	zassert_equal(panel.Read().myEncoderCount, -42);
	zassert_equal(GpioPanel::GetCountsPerStep(), 2);
}

// Falling back to 0 would look like a big turn, and change the speed.
ZTEST(gpio_panel, test_encoder_failure_is_no_movement)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	fake_encoder_count = 500;
	static_cast<void>(panel.Read());
	fake_is_encoder_failing = true;
	fake_encoder_count = 600;
	zassert_equal(panel.Read().myEncoderCount, 500);

	fake_is_gpio_failing = true;
	zassert_equal(panel.Read().myEncoderCount, 500);
}

ZTEST_SUITE(gpio_panel, nullptr, nullptr, Reset, nullptr, nullptr);
