// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "panel/panel.hpp"

#include <limits>

using Spindle::Debouncer;
using Spindle::Inputs;
using Spindle::Panel;
using Spindle::Pins;
using Spindle::SelectorPosition;

namespace
{
	constexpr std::uint32_t passMs{10};
	constexpr std::uint8_t countsPerStep{2};

	class Bench
	{
	public:
		Bench()
		{
			myPins.myIsEStopOpen = false;
		}

		// Lets everything settle.
		void Settle()
		{
			for (int i{0}; i < 10; ++i)
			{
				Step();
			}
		}

		const Inputs &Step(std::uint32_t anElapsedMs = passMs)
		{
			myInputs = myPanel.Update(myPins, anElapsedMs);
			return myInputs;
		}

		Panel myPanel{countsPerStep};
		Pins myPins{};
		Inputs myInputs{};
	};
}

ZTEST(debouncer, test_follows_a_steady_value)
{
	Debouncer<bool> debouncer{false, 20};
	zassert_false(debouncer.Update(true, passMs));
	zassert_false(debouncer.Update(true, passMs));
	zassert_true(debouncer.Update(true, passMs));
}

ZTEST(debouncer, test_ignores_bouncing)
{
	Debouncer<bool> debouncer{false, 20};
	for (int i{0}; i < 20; ++i)
	{
		zassert_false(debouncer.Update((i % 2) == 0, passMs));
	}
}

ZTEST(debouncer, test_a_long_pass_with_one_reading_is_not_enough)
{
	Debouncer<bool> debouncer{false, 20};
	zassert_false(debouncer.Update(true, 100));
	zassert_false(debouncer.Update(false, 100));
	zassert_false(debouncer.Update(true, 100));
	zassert_true(debouncer.Update(true, 100));
}

ZTEST(debouncer, test_time_cannot_overflow)
{
	Debouncer<bool> debouncer{false, 20};
	static_cast<void>(debouncer.Update(true, passMs));
	zassert_true(debouncer.Update(true, std::numeric_limits<std::uint32_t>::max()));
	zassert_true(debouncer.Update(true, std::numeric_limits<std::uint32_t>::max()));
}

ZTEST(estop, test_pressed_at_power_up_until_shown_otherwise)
{
	Bench bench{};
	zassert_true(bench.Step().myIsEStopPressed);
	bench.Settle();
	zassert_false(bench.myInputs.myIsEStopPressed);
}

ZTEST(estop, test_press_counts_at_once)
{
	Bench bench{};
	bench.Settle();
	bench.myPins.myIsEStopOpen = true;
	zassert_true(bench.Step().myIsEStopPressed);
}

ZTEST(estop, test_release_must_be_steady)
{
	Bench bench{};
	bench.Settle();
	for (int i{0}; i < 20; ++i)
	{
		bench.myPins.myIsEStopOpen = (i % 4) == 0;
		zassert_true(bench.Step().myIsEStopPressed);
	}
}

ZTEST(selector, test_positions)
{
	Bench bench{};
	bench.Settle();
	zassert_equal(bench.myInputs.mySelector, SelectorPosition::Off);

	bench.myPins.myIsForwardClosed = true;
	bench.Settle();
	zassert_equal(bench.myInputs.mySelector, SelectorPosition::Forward);

	bench.myPins.myIsForwardClosed = false;
	bench.myPins.myIsReverseClosed = true;
	bench.Settle();
	zassert_equal(bench.myInputs.mySelector, SelectorPosition::Reverse);
}

ZTEST(selector, test_both_contacts_closed_is_unknown)
{
	Bench bench{};
	bench.myPins.myIsForwardClosed = true;
	bench.myPins.myIsReverseClosed = true;
	bench.Settle();
	zassert_equal(bench.myInputs.mySelector, SelectorPosition::Unknown);
}

ZTEST(selector, test_bouncing_is_ignored)
{
	Bench bench{};
	bench.Settle();
	for (int i{0}; i < 20; ++i)
	{
		bench.myPins.myIsForwardClosed = (i % 2) == 0;
		zassert_equal(bench.Step().mySelector, SelectorPosition::Off);
	}
}

// Otherwise it would seem to be at Off for a moment, which allows a start.
ZTEST(selector, test_position_at_power_up_is_seen_at_once)
{
	Bench bench{};
	bench.myPins.myIsForwardClosed = true;
	zassert_equal(bench.Step().mySelector, SelectorPosition::Forward);
}

ZTEST(buttons, test_each_button)
{
	Bench bench{};
	bench.Settle();
	zassert_false(bench.myInputs.myIsJogForwardPressed || bench.myInputs.myIsJogReversePressed ||
				  bench.myInputs.myIsAlarmClearPressed || bench.myInputs.myIsHoldPressed);

	bench.myPins.myIsJogForwardClosed = true;
	bench.Settle();
	zassert_true(bench.myInputs.myIsJogForwardPressed);
	zassert_false(bench.myInputs.myIsJogReversePressed || bench.myInputs.myIsAlarmClearPressed || bench.myInputs.myIsHoldPressed);

	bench.myPins = Pins{};
	bench.myPins.myIsJogReverseClosed = true;
	bench.Settle();
	zassert_true(bench.myInputs.myIsJogReversePressed);
	zassert_false(bench.myInputs.myIsJogForwardPressed || bench.myInputs.myIsAlarmClearPressed || bench.myInputs.myIsHoldPressed);

	bench.myPins = Pins{};
	bench.myPins.myIsAlarmClearClosed = true;
	bench.Settle();
	zassert_true(bench.myInputs.myIsAlarmClearPressed);
	zassert_false(bench.myInputs.myIsJogForwardPressed || bench.myInputs.myIsJogReversePressed || bench.myInputs.myIsHoldPressed);

	bench.myPins = Pins{};
	bench.myPins.myIsHoldClosed = true;
	bench.Settle();
	zassert_true(bench.myInputs.myIsHoldPressed);
	zassert_false(bench.myInputs.myIsJogForwardPressed || bench.myInputs.myIsJogReversePressed || bench.myInputs.myIsAlarmClearPressed);
}

ZTEST(buttons, test_bouncing_is_ignored)
{
	Bench bench{};
	bench.Settle();
	for (int i{0}; i < 20; ++i)
	{
		bench.myPins.myIsHoldClosed = (i % 2) == 0;
		zassert_false(bench.Step().myIsHoldPressed);
	}
}

ZTEST(encoder, test_position_at_power_up_is_no_movement)
{
	Bench bench{};
	bench.myPins.myEncoderCount = 1000;
	zassert_equal(bench.Step().myEncoderSteps, 0);
	zassert_equal(bench.Step().myEncoderSteps, 0);
}

ZTEST(encoder, test_steps_both_ways)
{
	Bench bench{};
	bench.Settle();
	bench.myPins.myEncoderCount = 6;
	zassert_equal(bench.Step().myEncoderSteps, 3);
	zassert_equal(bench.Step().myEncoderSteps, 0);
	bench.myPins.myEncoderCount = 2;
	zassert_equal(bench.Step().myEncoderSteps, -2);
}

ZTEST(encoder, test_part_steps_are_kept)
{
	Bench bench{};
	bench.Settle();
	bench.myPins.myEncoderCount = 3;
	zassert_equal(bench.Step().myEncoderSteps, 1);
	bench.myPins.myEncoderCount = 4;
	zassert_equal(bench.Step().myEncoderSteps, 1);
}

ZTEST(encoder, test_trembling_makes_no_steps)
{
	Bench bench{};
	bench.Settle();
	bench.myPins.myEncoderCount = 2;
	zassert_equal(bench.Step().myEncoderSteps, 1);
	for (int i{0}; i < 10; ++i)
	{
		bench.myPins.myEncoderCount = ((i % 2) == 0) ? 1 : 2;
		zassert_equal(bench.Step().myEncoderSteps, 0);
	}
}

ZTEST(encoder, test_count_may_wrap_around)
{
	Bench bench{};
	bench.myPins.myEncoderCount = std::numeric_limits<std::int32_t>::max() - 1;
	bench.Settle();
	bench.myPins.myEncoderCount = std::numeric_limits<std::int32_t>::min() + 2;
	zassert_equal(bench.Step().myEncoderSteps, 2);
}

ZTEST(encoder, test_zero_counts_per_step_counts_as_one)
{
	Panel panel{0};
	Pins pins{};
	static_cast<void>(panel.Update(pins, passMs));
	pins.myEncoderCount = 5;
	zassert_equal(panel.Update(pins, passMs).myEncoderSteps, 5);
}

ZTEST_SUITE(debouncer, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(estop, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(selector, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(buttons, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(encoder, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(buttons, test_gear_buttons)
{
	Bench bench{};
	bench.myPins.myIsNextGearClosed = true;
	bench.Settle();
	zassert_true(bench.myInputs.myIsNextGearPressed);
	zassert_false(bench.myInputs.myIsPreviousGearPressed);
	bench.myPins.myIsNextGearClosed = false;
	bench.myPins.myIsPreviousGearClosed = true;
	bench.Settle();
	zassert_false(bench.myInputs.myIsNextGearPressed);
	zassert_true(bench.myInputs.myIsPreviousGearPressed);
}
