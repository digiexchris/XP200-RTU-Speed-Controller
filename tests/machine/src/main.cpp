// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "machine/machine.hpp"

using Spindle::Advice;
using Spindle::Config;
using Spindle::DriveStatus;
using Spindle::Inputs;
using Spindle::Machine;
using Spindle::SelectorPosition;
using Spindle::State;
using Spindle::SyncState;
using Spindle::Target;

namespace
{
	constexpr std::uint32_t stepMs{10};

	// A machine with a panel and a drive that tests can set directly.
	class Panel
	{
	public:
		Panel()
		{
			myInputs.myIsEStopPressed = false;
			myStatus.myIsConnected = true;
			myStatus.myIsDisabled = true;
			myStatus.myMaxSpeed = 5000; // so that 1% is 50 r/min
		}

		Target Step()
		{
			const Target target{myMachine.Decide(myInputs, myStatus, stepMs)};
			myInputs.myEncoderSteps = 0;
			return target;
		}

		Target StepFor(std::uint32_t aTimeMs)
		{
			Target target{};
			for (std::uint32_t time{0}; time < aTimeMs; time += stepMs)
			{
				target = Step();
			}
			return target;
		}

		Target Select(SelectorPosition aPosition)
		{
			myInputs.mySelector = aPosition;
			return Step();
		}

		Target Turn(std::int32_t aStepCount)
		{
			myInputs.myEncoderSteps = aStepCount;
			return Step();
		}

		Target PressHold()
		{
			myInputs.myIsHoldPressed = true;
			const Target target{Step()};
			myInputs.myIsHoldPressed = false;
			static_cast<void>(Step());
			return target;
		}

		Target PressClear()
		{
			myInputs.myIsAlarmClearPressed = true;
			const Target target{Step()};
			myInputs.myIsAlarmClearPressed = false;
			static_cast<void>(Step());
			return target;
		}

		State GetState() const { return myMachine.GetState(); }

		// Past the power-up interlock, at 1000 r/min selected.
		void MakeReady()
		{
			static_cast<void>(Step());
			static_cast<void>(Turn(20 - myMachine.GetSpeedPercent()));
			zassert_equal(myMachine.GetState(), State::Stopped);
			zassert_equal(myMachine.GetSelectedSpeed(), 1000);
		}

		void MakeRunning()
		{
			MakeReady();
			static_cast<void>(Select(SelectorPosition::Forward));
			myStatus.mySpeed = 1000;
			static_cast<void>(Step());
			zassert_equal(myMachine.GetState(), State::Running);
		}

		void MakeHolding()
		{
			MakeReady();
			static_cast<void>(PressHold());
			static_cast<void>(StepFor(200));
			zassert_equal(myMachine.GetState(), State::Holding);
		}

		Machine myMachine{Config{}};
		Inputs myInputs{};
		DriveStatus myStatus{};
	};

	void AssertTarget(const Target &aTarget, bool anIsEnabled, std::int32_t aSpeed)
	{
		zassert_equal(aTarget.myIsEnabled, anIsEnabled, "enabled: %d", aTarget.myIsEnabled);
		zassert_equal(aTarget.mySpeed, aSpeed, "speed: %d", aTarget.mySpeed);
	}

	void AssertOff(const Target &aTarget)
	{
		AssertTarget(aTarget, false, 0);
		zassert_false(aTarget.myIsPositionHeld);
	}
}

ZTEST_SUITE(power_up, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(estop, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(running, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(stopping, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(hold, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(jog, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(faults, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(locked, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(manual, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(config, nullptr, nullptr, nullptr, nullptr, nullptr);

// Power-up

ZTEST(power_up, test_default_inputs_are_safe)
{
	Machine machine{Config{}};
	AssertOff(machine.Decide(Inputs{}, DriveStatus{}, stepMs));
	zassert_equal(machine.GetState(), State::EStopped);
}

ZTEST(power_up, test_starts_at_no_speed_and_default_jog)
{
	Panel panel;
	static_cast<void>(panel.Step());
	zassert_equal(panel.myMachine.GetSpeedPercent(), 0);
	zassert_equal(panel.myMachine.GetSelectedSpeed(), 0);
	zassert_equal(panel.myMachine.GetJogPercent(), 10);
	zassert_false(panel.myMachine.IsHoldOn());
}

ZTEST(power_up, test_selector_already_on_does_not_start)
{
	Panel panel;
	AssertOff(panel.Select(SelectorPosition::Forward));
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.myMachine.GetState(), State::Interlocked);

	AssertOff(panel.Select(SelectorPosition::Off));
	zassert_equal(panel.myMachine.GetState(), State::Stopped);
	zassert_true(panel.Select(SelectorPosition::Forward).myIsEnabled);
}

ZTEST(power_up, test_jog_already_pressed_does_not_start)
{
	Panel panel;
	panel.myInputs.myIsJogForwardPressed = true;
	AssertOff(panel.StepFor(100));
	panel.myInputs.myIsJogReversePressed = true;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.myMachine.GetState(), State::Interlocked);
}

ZTEST(power_up, test_buttons_already_pressed_are_not_presses)
{
	Panel panel;
	panel.myStatus.myAlarmCode = 5U;
	panel.myInputs.myIsHoldPressed = true;
	panel.myInputs.myIsAlarmClearPressed = true;
	zassert_equal(panel.Step().myAlarmClearCount, 0U);
	panel.myStatus.myAlarmCode = 0U;
	static_cast<void>(panel.StepFor(100));
	zassert_false(panel.myMachine.IsHoldOn());
}

// E-stop

ZTEST(estop, test_disables_at_once_from_running)
{
	Panel panel;
	panel.MakeRunning();
	panel.myInputs.myIsEStopPressed = true;
	AssertOff(panel.Step());
	zassert_equal(panel.myMachine.GetState(), State::EStopped);
}

ZTEST(estop, test_disables_from_jogging_stopping_and_holding)
{
	Panel jogging;
	jogging.MakeReady();
	jogging.myInputs.myIsJogForwardPressed = true;
	zassert_true(jogging.Step().myIsEnabled);
	jogging.myInputs.myIsEStopPressed = true;
	AssertOff(jogging.Step());

	Panel stopping;
	stopping.MakeRunning();
	zassert_true(stopping.Select(SelectorPosition::Off).myIsEnabled);
	stopping.myInputs.myIsEStopPressed = true;
	AssertOff(stopping.Step());

	Panel holding;
	holding.MakeHolding();
	holding.myInputs.myIsEStopPressed = true;
	AssertOff(holding.Step());
}

ZTEST(estop, test_wins_over_alarm_and_lost_connection)
{
	Panel panel;
	panel.MakeRunning();
	panel.myInputs.myIsEStopPressed = true;
	panel.myStatus.myAlarmCode = 5U;
	panel.myStatus.myIsConnected = false;
	AssertOff(panel.Step());
	zassert_equal(panel.myMachine.GetState(), State::EStopped);
}

ZTEST(estop, test_release_does_not_restart_until_selector_was_off)
{
	Panel panel;
	panel.MakeRunning();
	panel.myInputs.myIsEStopPressed = true;
	static_cast<void>(panel.Step());
	panel.myInputs.myIsEStopPressed = false;
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.GetState(), State::EStopped);
	AssertOff(panel.PressClear());
	zassert_equal(panel.GetState(), State::EStopped, "the switch isn't at Off");

	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.GetState(), State::EStopped, "nobody pressed clear");
	AssertOff(panel.PressClear());
	zassert_equal(panel.GetState(), State::Stopped);
	AssertTarget(panel.Select(SelectorPosition::Reverse), true, -1000);
}

ZTEST(estop, test_clear_does_nothing_while_pressed)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsEStopPressed = true;
	static_cast<void>(panel.PressClear());
	panel.myInputs.myIsEStopPressed = false;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::EStopped);
}

ZTEST(estop, test_clear_waits_for_the_drive_to_confirm)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsEStopPressed = true;
	static_cast<void>(panel.Step());
	panel.myInputs.myIsEStopPressed = false;
	panel.myStatus.myIsDisabled = false;
	static_cast<void>(panel.PressClear());
	zassert_equal(panel.GetState(), State::EStopped);
	zassert_equal(panel.myMachine.GetAdvice(), Advice::Wait);
	panel.myStatus.myIsDisabled = true;
	static_cast<void>(panel.PressClear());
	zassert_equal(panel.GetState(), State::Stopped);
}

// The panel counts the e-stop as pressed until it has read it a few times.
ZTEST(estop, test_the_first_moments_after_power_up_need_no_clear)
{
	Panel panel;
	panel.myInputs.myIsEStopPressed = true;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::EStopped);
	panel.myInputs.myIsEStopPressed = false;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(estop, test_pressed_since_power_up_needs_clear)
{
	Panel panel;
	panel.myInputs.myIsEStopPressed = true;
	AssertOff(panel.StepFor(1000));
	panel.myInputs.myIsEStopPressed = false;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::EStopped);
}

ZTEST(estop, test_moving_selector_while_pressed_does_not_count)
{
	Panel panel;
	panel.MakeRunning();
	panel.myInputs.myIsEStopPressed = true;
	static_cast<void>(panel.Select(SelectorPosition::Off));
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	panel.myInputs.myIsEStopPressed = false;
	AssertOff(panel.StepFor(100));
}

ZTEST(estop, test_turns_hold_off)
{
	Panel panel;
	panel.MakeHolding();
	panel.myInputs.myIsEStopPressed = true;
	static_cast<void>(panel.Step());
	panel.myInputs.myIsEStopPressed = false;
	AssertOff(panel.StepFor(1000));
	zassert_false(panel.myMachine.IsHoldOn());
	AssertOff(panel.PressClear());
	zassert_equal(panel.myMachine.GetState(), State::Stopped);
}

ZTEST(estop, test_hold_press_during_estop_is_ignored)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsEStopPressed = true;
	static_cast<void>(panel.PressHold());
	panel.myInputs.myIsEStopPressed = false;
	AssertOff(panel.StepFor(1000));
	zassert_false(panel.myMachine.IsHoldOn());
}

ZTEST(estop, test_hold_press_before_selector_was_off_is_ignored)
{
	Panel panel;
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	static_cast<void>(panel.PressHold());
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertOff(panel.StepFor(1000));
	zassert_false(panel.myMachine.IsHoldOn());
}

// Running

ZTEST(running, test_forward_and_reverse)
{
	Panel panel;
	panel.MakeReady();
	AssertTarget(panel.Select(SelectorPosition::Forward), true, 1000);
	AssertTarget(panel.Select(SelectorPosition::Reverse), true, -1000);
	zassert_equal(panel.myMachine.GetState(), State::Running);
}

ZTEST(running, test_encoder_changes_speed_in_the_same_update)
{
	Panel panel;
	panel.MakeRunning();
	AssertTarget(panel.Turn(2), true, 1100);
	AssertTarget(panel.Turn(-4), true, 900);
}

ZTEST(running, test_speed_stays_within_limits)
{
	Panel panel;
	panel.MakeRunning();
	AssertTarget(panel.Turn(INT32_MAX), true, 5000);
	zassert_equal(panel.myMachine.GetSpeedPercent(), 100);
	AssertTarget(panel.Turn(INT32_MIN), true, 0);
	zassert_equal(panel.myMachine.GetSpeedPercent(), 0);
	zassert_equal(panel.myMachine.GetState(), State::Running);
}

ZTEST(running, test_speed_is_a_percentage_of_the_drives_maximum)
{
	Panel panel;
	panel.myStatus.myMaxSpeed = 3500;
	static_cast<void>(panel.Step());
	static_cast<void>(panel.Turn(1));
	zassert_equal(panel.myMachine.GetSpeedPercent(), 1);
	zassert_equal(panel.myMachine.GetSelectedSpeed(), 35);
	AssertTarget(panel.Select(SelectorPosition::Forward), true, 35);
	AssertTarget(panel.Turn(49), true, 1750);
	AssertTarget(panel.Turn(50), true, 3500);
}

ZTEST(running, test_never_more_than_the_drive_accepts)
{
	Panel panel;
	panel.myStatus.myMaxSpeed = 6000; // the drive takes this as its limit, but no speed above 5000
	panel.MakeReady();
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	AssertTarget(panel.Turn(INT32_MAX), true, 5000);

	panel.myStatus.myMaxSpeed = -1;
	AssertTarget(panel.Step(), true, 0);
}

ZTEST(running, test_selection_survives_a_lost_connection)
{
	Panel panel;
	panel.MakeRunning();
	panel.myStatus = DriveStatus{};
	AssertOff(panel.Step());
	zassert_equal(panel.myMachine.GetSpeedPercent(), 20);
	zassert_equal(panel.myMachine.GetSelectedSpeed(), 1000);
}

ZTEST(running, test_speed_can_be_set_while_stopped)
{
	Panel panel;
	panel.MakeReady();
	AssertOff(panel.Turn(1));
	zassert_equal(panel.myMachine.GetSelectedSpeed(), 1050);
}

ZTEST(running, test_jog_buttons_do_nothing)
{
	Panel panel;
	panel.MakeRunning();
	panel.myInputs.myIsJogReversePressed = true;
	AssertTarget(panel.Step(), true, 1000);
	zassert_equal(panel.myMachine.GetState(), State::Running);
}

// Normal stop

ZTEST(stopping, test_slows_down_enabled_then_disables)
{
	Panel panel;
	panel.MakeRunning();
	AssertTarget(panel.Select(SelectorPosition::Off), true, 0);
	AssertTarget(panel.StepFor(1000), true, 0);
	zassert_equal(panel.myMachine.GetState(), State::Stopping);

	panel.myStatus.mySpeed = 0;
	AssertOff(panel.StepFor(200));
	zassert_equal(panel.myMachine.GetState(), State::Stopped);
	zassert_equal(panel.myMachine.GetSelectedSpeed(), 1000);
}

ZTEST(stopping, test_reverse_speed_is_not_standstill)
{
	Panel panel;
	panel.MakeRunning();
	panel.myStatus.mySpeed = -1000;
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertTarget(panel.StepFor(1000), true, 0);
}

ZTEST(stopping, test_passing_zero_is_not_standstill)
{
	Panel panel;
	panel.MakeRunning();
	static_cast<void>(panel.Select(SelectorPosition::Off));
	panel.myStatus.mySpeed = 0;
	AssertTarget(panel.StepFor(50), true, 0);
	panel.myStatus.mySpeed = -500;
	AssertTarget(panel.StepFor(500), true, 0);
	// The time at standstill starts again.
	panel.myStatus.mySpeed = 0;
	AssertTarget(panel.StepFor(50), true, 0);
	AssertOff(panel.StepFor(100));
}

ZTEST(stopping, test_time_limit_disables_and_turns_hold_off)
{
	Panel panel;
	panel.MakeRunning();
	static_cast<void>(panel.PressHold());
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertTarget(panel.StepFor(4900), true, 0);
	AssertOff(panel.StepFor(200));
	zassert_equal(panel.myMachine.GetState(), State::Stopped);
	zassert_false(panel.myMachine.IsHoldOn());
}

ZTEST(stopping, test_time_limit_starts_again_for_each_stop)
{
	Panel panel;
	panel.MakeRunning();
	static_cast<void>(panel.Select(SelectorPosition::Off));
	static_cast<void>(panel.StepFor(4000));
	AssertTarget(panel.Select(SelectorPosition::Forward), true, 1000);
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertTarget(panel.StepFor(4000), true, 0);
}

// Hold

ZTEST(hold, test_off_by_default_so_stop_ends_disabled)
{
	Panel panel;
	panel.MakeRunning();
	static_cast<void>(panel.Select(SelectorPosition::Off));
	panel.myStatus.mySpeed = 0;
	AssertOff(panel.StepFor(1000));
}

ZTEST(hold, test_position_is_held_only_after_standstill)
{
	Panel panel;
	panel.MakeRunning();
	static_cast<void>(panel.PressHold());
	zassert_true(panel.myMachine.IsHoldOn());
	zassert_equal(panel.myMachine.GetState(), State::Running);

	static_cast<void>(panel.Select(SelectorPosition::Off));
	zassert_false(panel.StepFor(500).myIsPositionHeld);

	panel.myStatus.mySpeed = 0;
	const Target target{panel.StepFor(200)};
	AssertTarget(target, true, 0);
	zassert_true(target.myIsPositionHeld);
	zassert_equal(panel.myMachine.GetState(), State::Holding);
	AssertTarget(panel.StepFor(10000), true, 0);
}

ZTEST(hold, test_turning_on_while_stopped_brakes_first)
{
	Panel panel;
	panel.MakeReady();
	panel.myStatus.mySpeed = 500; // still coasting
	const Target target{panel.PressHold()};
	AssertTarget(target, true, 0);
	zassert_false(target.myIsPositionHeld);
	zassert_equal(panel.myMachine.GetState(), State::Stopping);
	panel.myStatus.mySpeed = 0;
	zassert_true(panel.StepFor(200).myIsPositionHeld);
}

ZTEST(hold, test_turning_off_releases_the_spindle)
{
	Panel panel;
	panel.MakeHolding();
	AssertOff(panel.PressHold());
	zassert_equal(panel.myMachine.GetState(), State::Stopped);
}

ZTEST(hold, test_held_button_toggles_once)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsHoldPressed = true;
	static_cast<void>(panel.StepFor(1000));
	zassert_true(panel.myMachine.IsHoldOn());
}

ZTEST(hold, test_running_and_jogging_release_the_position)
{
	Panel running;
	running.MakeHolding();
	const Target runTarget{running.Select(SelectorPosition::Forward)};
	AssertTarget(runTarget, true, 1000);
	zassert_false(runTarget.myIsPositionHeld);
	zassert_true(running.myMachine.IsHoldOn());

	Panel jogging;
	jogging.MakeHolding();
	jogging.myInputs.myIsJogForwardPressed = true;
	const Target jogTarget{jogging.Step()};
	AssertTarget(jogTarget, true, 100);
	zassert_false(jogTarget.myIsPositionHeld);
}

// Jog

ZTEST(jog, test_runs_only_while_pressed)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsJogForwardPressed = true;
	AssertTarget(panel.Step(), true, 100);
	zassert_equal(panel.myMachine.GetState(), State::Jogging);
	panel.myInputs.myIsJogForwardPressed = false;
	AssertTarget(panel.Step(), true, 0);
	AssertOff(panel.StepFor(200));

	panel.myInputs.myIsJogReversePressed = true;
	AssertTarget(panel.Step(), true, -100);
}

ZTEST(jog, test_both_buttons_stop)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsJogForwardPressed = true;
	static_cast<void>(panel.Step());
	panel.myInputs.myIsJogReversePressed = true;
	AssertTarget(panel.Step(), true, 0);
	AssertOff(panel.StepFor(200));
}

// Together, these three buttons show the panel's address. Nobody presses or releases them
// at exactly the same time.
ZTEST(jog, test_not_while_alarm_clear_is_pressed_nor_until_the_buttons_are_released)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsAlarmClearPressed = true;
	AssertOff(panel.Step());
	panel.myInputs.myIsJogForwardPressed = true;
	AssertOff(panel.Step());
	panel.myInputs.myIsJogReversePressed = true;
	AssertOff(panel.Step());
	panel.myInputs.myIsAlarmClearPressed = false;
	AssertOff(panel.Step());
	panel.myInputs.myIsJogForwardPressed = false;
	AssertOff(panel.Step());
	panel.myInputs.myIsJogReversePressed = false;
	AssertOff(panel.Step());

	panel.myInputs.myIsJogReversePressed = true;
	AssertTarget(panel.Step(), true, -100);
	panel.myInputs.myIsAlarmClearPressed = true;
	AssertTarget(panel.Step(), true, 0);
}

ZTEST(jog, test_encoder_changes_percentage_not_speed)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsJogForwardPressed = true;
	static_cast<void>(panel.Step());
	AssertTarget(panel.Turn(2), true, 200);
	zassert_equal(panel.myMachine.GetJogPercent(), 20);
	zassert_equal(panel.myMachine.GetSelectedSpeed(), 1000);
}

ZTEST(jog, test_percentage_is_kept_for_the_next_jog)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsJogForwardPressed = true;
	static_cast<void>(panel.Turn(2));
	panel.myInputs.myIsJogForwardPressed = false;
	static_cast<void>(panel.StepFor(200));
	panel.myInputs.myIsJogReversePressed = true;
	AssertTarget(panel.Step(), true, -200);
}

ZTEST(jog, test_percentage_limits)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsJogForwardPressed = true;
	AssertTarget(panel.Turn(INT32_MAX), true, 1000);
	AssertTarget(panel.Turn(INT32_MIN), true, 50);
}

ZTEST(jog, test_never_slower_than_the_minimum)
{
	Panel panel;
	static_cast<void>(panel.Turn(2)); // 100 r/min selected
	panel.myInputs.myIsJogForwardPressed = true;
	AssertTarget(panel.Turn(-1), true, 10); // 5% would be 5 r/min
}

ZTEST(jog, test_never_faster_than_the_selected_speed)
{
	Panel panel;
	static_cast<void>(panel.Step()); // 0% selected
	panel.myInputs.myIsJogForwardPressed = true;
	AssertTarget(panel.Step(), true, 0);
}

ZTEST(jog, test_selector_takes_over)
{
	Panel panel;
	panel.MakeReady();
	panel.myInputs.myIsJogReversePressed = true;
	static_cast<void>(panel.Step());
	AssertTarget(panel.Select(SelectorPosition::Forward), true, 1000);
	zassert_equal(panel.myMachine.GetState(), State::Running);
}

// Faults

ZTEST(faults, test_alarm_stays_until_it_is_cleared)
{
	Panel panel;
	panel.MakeRunning();
	panel.myStatus.myAlarmCode = 5U;
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::Alarm);
	zassert_equal(panel.myMachine.GetDetail(), 5U);

	// Also if the drive's alarm goes away by itself.
	panel.myStatus.myAlarmCode = 0U;
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.GetState(), State::Alarm);
	zassert_equal(panel.myMachine.GetDetail(), 5U, "still says which");
	AssertOff(panel.PressClear());
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(faults, test_alarm_clear_is_sent_once_per_press)
{
	Panel panel;
	panel.MakeReady();
	panel.myStatus.myAlarmCode = 5U;
	zassert_equal(panel.Step().myAlarmClearCount, 0U);
	panel.myInputs.myIsAlarmClearPressed = true;
	zassert_equal(panel.Step().myAlarmClearCount, 1U);
	zassert_equal(panel.StepFor(100).myAlarmClearCount, 1U);
	panel.myInputs.myIsAlarmClearPressed = false;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Alarm, "the drive hasn't cleared it yet");
	zassert_equal(panel.PressClear().myAlarmClearCount, 2U);
	panel.myStatus.myAlarmCode = 0U;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(faults, test_old_press_does_not_clear_an_alarm_that_ends_later)
{
	Panel panel;
	panel.MakeReady();
	panel.myStatus.myAlarmCode = 5U;
	static_cast<void>(panel.Step());
	static_cast<void>(panel.PressClear());
	static_cast<void>(panel.StepFor(3000));
	panel.myStatus.myAlarmCode = 0U;
	static_cast<void>(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Alarm);
}

ZTEST(faults, test_alarm_clear_needs_the_switch_at_off_and_no_jog)
{
	Panel panel;
	panel.MakeRunning();
	panel.myStatus.myAlarmCode = 5U;
	static_cast<void>(panel.Step());
	zassert_equal(panel.myMachine.GetAdvice(), Advice::TurnOff);
	zassert_equal(panel.PressClear().myAlarmClearCount, 0U);
	static_cast<void>(panel.Select(SelectorPosition::Off));
	panel.myInputs.myIsJogForwardPressed = true;
	zassert_equal(panel.PressClear().myAlarmClearCount, 0U);
	panel.myInputs.myIsJogForwardPressed = false;
	static_cast<void>(panel.Step());
	zassert_equal(panel.myMachine.GetAdvice(), Advice::PressClear);
	zassert_equal(panel.PressClear().myAlarmClearCount, 1U);
}

ZTEST(faults, test_alarm_clear_does_nothing_without_alarm)
{
	Panel panel;
	panel.MakeRunning();
	const Target target{panel.PressClear()};
	zassert_equal(target.myAlarmClearCount, 0U);
	AssertTarget(target, true, 1000);
}

ZTEST(faults, test_lost_connection_only_needs_the_switch_at_off)
{
	Panel panel;
	panel.MakeRunning();
	panel.myStatus.myIsConnected = false;
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::Disconnected);
	panel.myStatus.myIsConnected = true;
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.GetState(), State::Interlocked);
	zassert_equal(panel.myMachine.GetAdvice(), Advice::TurnOff);
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertTarget(panel.Select(SelectorPosition::Forward), true, 1000);
}

// It can be back before the machine has looked.
ZTEST(faults, test_short_loss_of_the_connection_also_stops_the_spindle)
{
	Panel panel;
	panel.MakeRunning();
	++panel.myStatus.myLossCount;
	AssertOff(panel.Step());
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.GetState(), State::Interlocked);
}

ZTEST(faults, test_faults_turn_hold_off)
{
	Panel alarm;
	alarm.MakeHolding();
	alarm.myStatus.myAlarmCode = 5U;
	static_cast<void>(alarm.Step());
	zassert_false(alarm.myMachine.IsHoldOn());

	Panel disconnected;
	disconnected.MakeHolding();
	disconnected.myStatus.myIsConnected = false;
	static_cast<void>(disconnected.Step());
	zassert_false(disconnected.myMachine.IsHoldOn());

	Panel mismatched;
	mismatched.MakeHolding();
	++mismatched.myStatus.myMismatchCount;
	AssertOff(mismatched.Step());
	zassert_false(mismatched.myMachine.IsHoldOn());
}

// Someone else changed what the panel had set in the drive.
ZTEST(faults, test_mismatch_stays_until_it_is_cleared)
{
	Panel panel;
	panel.MakeRunning();
	++panel.myStatus.myMismatchCount;
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::Mismatch);
	static_cast<void>(panel.PressClear());
	zassert_equal(panel.GetState(), State::Mismatch, "the switch isn't at Off");

	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.GetState(), State::Mismatch);
	zassert_equal(panel.PressClear().myAlarmClearCount, 0U, "the drive has no alarm");
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(faults, test_refused_commands_are_a_fault)
{
	Panel panel;
	panel.MakeRunning();
	++panel.myStatus.myRefusalCount;
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::Refused);
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertOff(panel.StepFor(1000));
	zassert_equal(panel.GetState(), State::Refused);
	static_cast<void>(panel.PressClear());
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(faults, test_each_fault_is_shown_and_cleared)
{
	Panel panel;
	panel.MakeReady();
	panel.myStatus.myAlarmCode = 5U;
	++panel.myStatus.myMismatchCount;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Alarm);
	static_cast<void>(panel.PressClear());
	panel.myStatus.myAlarmCode = 0U;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Mismatch);
	static_cast<void>(panel.PressClear());
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(faults, test_lost_connection_does_not_clear_a_fault)
{
	Panel panel;
	panel.MakeReady();
	panel.myStatus.myAlarmCode = 5U;
	static_cast<void>(panel.Step());
	panel.myStatus.myAlarmCode = 0U;
	panel.myStatus.myIsConnected = false;
	static_cast<void>(panel.PressClear());
	zassert_equal(panel.GetState(), State::Disconnected);
	panel.myStatus.myIsConnected = true;
	static_cast<void>(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Alarm);
}

// Setup: nothing on the panel does anything, except the e-stop

ZTEST(locked, test_setup_keeps_the_motor_off)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartSetup());
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::Setup);
	AssertOff(panel.Select(SelectorPosition::Forward));
	panel.myInputs.myIsJogForwardPressed = true;
	AssertOff(panel.PressHold());
	zassert_equal(panel.GetState(), State::Setup);

	panel.myInputs.myIsJogForwardPressed = false;
	panel.myMachine.StopSetup();
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Interlocked, "the switch has to be at Off first");
	zassert_false(panel.myMachine.IsHoldOn());
}

ZTEST(locked, test_setup_needs_the_switch_at_off)
{
	Panel panel;
	zassert_false(panel.myMachine.StartSetup(), "the panel hasn't been read yet");
	panel.MakeRunning();
	zassert_false(panel.myMachine.StartSetup());
	static_cast<void>(panel.Select(SelectorPosition::Off));
	zassert_false(panel.myMachine.StartSetup(), "slowing down");
	panel.myStatus.mySpeed = 0;
	static_cast<void>(panel.StepFor(200));
	zassert_true(panel.myMachine.StartSetup());
}

ZTEST(locked, test_setup_ends_by_itself)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartSetup());
	static_cast<void>(panel.StepFor(50000));
	zassert_true(panel.myMachine.StartSetup(), "prolongs it");
	static_cast<void>(panel.StepFor(50000));
	zassert_true(panel.myMachine.IsSetup());
	static_cast<void>(panel.StepFor(11000));
	zassert_false(panel.myMachine.IsSetup());
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(locked, test_setup_can_be_extended)
{
	Panel panel;
	panel.MakeReady();
	panel.myMachine.ExtendSetup();
	zassert_false(panel.myMachine.IsSetup(), "this doesn't start it");

	zassert_true(panel.myMachine.StartSetup());
	static_cast<void>(panel.StepFor(59000));
	panel.myMachine.ExtendSetup();
	static_cast<void>(panel.StepFor(59000));
	zassert_true(panel.myMachine.IsSetup());
	static_cast<void>(panel.StepFor(2000));
	zassert_false(panel.myMachine.IsSetup());
}

ZTEST(locked, test_estop_and_lost_connection_are_shown_during_setup)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartSetup());
	panel.myInputs.myIsEStopPressed = true;
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::EStopped);
	zassert_true(panel.myMachine.IsSetup());
	panel.myInputs.myIsEStopPressed = false;
	panel.myStatus.myIsConnected = false;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Disconnected);
	panel.myStatus.myIsConnected = true;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Setup);
	panel.myMachine.StopSetup();
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::EStopped, "still has to be cleared");
}

// Synchronizing: the drive gets new parameters

ZTEST(locked, test_synchronizing_lasts_until_the_drive_is_done)
{
	Panel panel;
	panel.MakeReady();
	zassert_false(panel.Step().myIsSyncAllowed);
	zassert_true(panel.myMachine.StartSetup());
	zassert_true(panel.myMachine.StartSynchronizing());
	zassert_false(panel.myMachine.IsSetup());
	panel.myStatus.mySync = SyncState::Working;
	const Target target{panel.StepFor(100000)};
	AssertOff(target);
	zassert_true(target.myIsSyncAllowed);
	zassert_equal(panel.GetState(), State::Synchronizing);
	zassert_false(panel.myMachine.StartSetup());
	zassert_false(panel.myMachine.StartManual(false));
	static_cast<void>(panel.PressClear());
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	zassert_equal(panel.GetState(), State::Synchronizing);

	panel.myStatus.mySync = SyncState::Done;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Interlocked);
}

ZTEST(locked, test_estop_and_lost_connection_do_not_end_synchronizing)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartSynchronizing());
	panel.myStatus.mySync = SyncState::Working;
	panel.myStatus.myIsConnected = false;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Disconnected);
	panel.myInputs.myIsEStopPressed = true;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::EStopped);
	panel.myInputs.myIsEStopPressed = false;
	panel.myStatus.myIsConnected = true;
	zassert_true(panel.Step().myIsSyncAllowed);
	zassert_equal(panel.GetState(), State::Synchronizing);
}

ZTEST(locked, test_failed_synchronizing_cannot_be_skipped)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartSynchronizing());
	panel.myStatus.mySync = SyncState::Failed;
	panel.myStatus.mySyncParameter = 75U;
	const Target target{panel.Step()};
	AssertOff(target);
	zassert_false(target.myIsSyncAllowed);
	zassert_equal(panel.GetState(), State::SyncFailed);
	zassert_equal(panel.myMachine.GetDetail(), 75U);
	static_cast<void>(panel.PressClear());
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	AssertOff(panel.StepFor(100000));
	zassert_equal(panel.GetState(), State::SyncFailed);
	zassert_false(panel.myMachine.StartSetup());
	zassert_true(panel.myMachine.StartSynchronizing(), "try again");
	panel.myStatus.mySync = SyncState::Working;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Synchronizing);
}

// If the drive won't take the parameters at all.
ZTEST(locked, test_failed_synchronizing_can_be_given_up)
{
	Panel panel;
	panel.MakeReady();
	zassert_false(panel.myMachine.StopSynchronizing(), "nothing to give up");
	zassert_true(panel.myMachine.StartSynchronizing());
	zassert_false(panel.myMachine.StopSynchronizing(), "not while the drive is still at it");
	zassert_equal(panel.myMachine.IsSynchronizing(), true);
	panel.myStatus.mySync = SyncState::Failed;
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	zassert_true(panel.myMachine.StopSynchronizing());
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Interlocked, "the switch was at Fwd");
	static_cast<void>(panel.Select(SelectorPosition::Off));
	zassert_equal(panel.GetState(), State::Stopped);
}

// At power-up, to finish what a power failure interrupted.
ZTEST(locked, test_can_start_synchronizing)
{
	Panel panel;
	zassert_true(panel.myMachine.StartSynchronizing());
	panel.myStatus.mySync = SyncState::Working;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Synchronizing);
}

ZTEST(locked, test_synchronizing_cannot_start_while_the_motor_is_in_use)
{
	Panel panel;
	panel.MakeRunning();
	zassert_false(panel.myMachine.StartSynchronizing());
	Panel manual;
	manual.MakeReady();
	zassert_true(manual.myMachine.StartManual(true));
	zassert_false(manual.myMachine.StartSynchronizing());
}

ZTEST(locked, test_motor_stays_off_until_the_drive_has_restarted)
{
	Panel panel;
	panel.MakeReady();
	panel.myStatus.myIsRestartNeeded = true;
	static_cast<void>(panel.Step());
	AssertOff(panel.Select(SelectorPosition::Forward));
	zassert_equal(panel.GetState(), State::RestartNeeded);
	panel.myStatus.myIsRestartNeeded = false;
	AssertOff(panel.StepFor(100));
	zassert_equal(panel.GetState(), State::Interlocked);
}

// Manual: the USB console has the controls

ZTEST(manual, test_console_runs_the_motor)
{
	Panel panel;
	panel.MakeReady();
	zassert_false(panel.myMachine.Run(10), "not in manual mode yet");
	zassert_true(panel.myMachine.StartManual(false));
	zassert_true(panel.myMachine.Run(10));
	AssertTarget(panel.Step(), true, 500);
	zassert_equal(panel.GetState(), State::Running);
	zassert_true(panel.myMachine.IsManual());
	zassert_equal(panel.myMachine.GetSelectedSpeed(), 500);
	zassert_true(panel.myMachine.Run(-20));
	AssertTarget(panel.Step(), true, -1000);
	zassert_true(panel.myMachine.IsReversed());
	zassert_false(panel.myMachine.Run(101));
	zassert_false(panel.myMachine.Run(-101));

	zassert_true(panel.myMachine.Run(0));
	AssertTarget(panel.Step(), true, 0);
	AssertOff(panel.StepFor(200));
	zassert_equal(panel.GetState(), State::Stopped);
	zassert_true(panel.myMachine.IsManual());
}

ZTEST(manual, test_panel_does_nothing_but_the_estop_works)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartManual(false));
	AssertOff(panel.Select(SelectorPosition::Forward));
	static_cast<void>(panel.Turn(10));
	panel.myInputs.myIsJogReversePressed = true;
	AssertOff(panel.PressHold());
	zassert_false(panel.myMachine.IsHoldOn());
	zassert_equal(panel.myMachine.GetSpeedPercent(), 20);
	zassert_true(panel.myMachine.Run(10));
	zassert_true(panel.Step().myIsEnabled);

	panel.myInputs.myIsEStopPressed = true;
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::EStopped);
	zassert_false(panel.myMachine.IsManual());
	zassert_false(panel.myMachine.Run(10));
}

ZTEST(manual, test_leaving_brakes_and_then_needs_the_switch_at_off)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartManual(false));
	zassert_true(panel.myMachine.Run(10));
	panel.myStatus.mySpeed = 500;
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	panel.myMachine.StopManual();
	AssertTarget(panel.Step(), true, 0);
	zassert_false(panel.myMachine.Run(10), "it is over");
	panel.myStatus.mySpeed = 0;
	AssertOff(panel.StepFor(200));
	zassert_false(panel.myMachine.IsManual());
	zassert_equal(panel.GetState(), State::Interlocked);
	static_cast<void>(panel.Select(SelectorPosition::Off));
	AssertTarget(panel.Select(SelectorPosition::Forward), true, 1000);
}

ZTEST(manual, test_cannot_start_while_something_else_is_going_on)
{
	Panel running;
	running.MakeRunning();
	zassert_false(running.myMachine.StartManual(false));
	zassert_false(running.myMachine.StartManual(true));

	Panel setup;
	setup.MakeReady();
	zassert_true(setup.myMachine.StartSetup());
	zassert_false(setup.myMachine.StartManual(true));

	Panel pressed;
	pressed.MakeReady();
	pressed.myInputs.myIsEStopPressed = true;
	static_cast<void>(pressed.Step());
	zassert_false(pressed.myMachine.StartManual(true));
	pressed.myInputs.myIsEStopPressed = false;
	static_cast<void>(pressed.Step());
	zassert_false(pressed.myMachine.StartManual(true), "not cleared yet");
}

ZTEST(manual, test_faults_end_it)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartManual(false));
	zassert_true(panel.myMachine.Run(10));
	static_cast<void>(panel.Step());
	panel.myStatus.myAlarmCode = 5U;
	AssertOff(panel.Step());
	zassert_equal(panel.GetState(), State::Alarm);
	zassert_false(panel.myMachine.IsManual());

	Panel disconnected;
	disconnected.MakeReady();
	zassert_true(disconnected.myMachine.StartManual(false));
	zassert_true(disconnected.myMachine.Run(10));
	static_cast<void>(disconnected.Step());
	disconnected.myStatus.myIsConnected = false;
	AssertOff(disconnected.Step());
	zassert_false(disconnected.myMachine.IsManual());
}

// The USB cable may have been pulled out.
ZTEST(manual, test_silent_console_with_a_running_motor_is_a_fault)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartManual(false));
	zassert_true(panel.myMachine.Run(10));
	zassert_true(panel.StepFor(29000).myIsEnabled);
	panel.myInputs.myIsConsoleActive = true;
	static_cast<void>(panel.Step());
	panel.myInputs.myIsConsoleActive = false;
	zassert_true(panel.StepFor(29000).myIsEnabled);
	AssertOff(panel.StepFor(2000));
	zassert_equal(panel.GetState(), State::ConsoleLost);
	zassert_false(panel.myMachine.IsManual());
	AssertOff(panel.StepFor(100000));
	static_cast<void>(panel.PressClear());
	zassert_equal(panel.GetState(), State::Stopped);
}

ZTEST(manual, test_silent_console_with_a_stopped_motor_just_ends_it)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartManual(false));
	static_cast<void>(panel.StepFor(299000));
	zassert_true(panel.myMachine.IsManual());
	static_cast<void>(panel.StepFor(2000));
	zassert_false(panel.myMachine.IsManual());
	zassert_equal(panel.GetState(), State::Stopped);
}

// Raw: the program sends nothing by itself, so that someone can try messages by hand.
ZTEST(manual, test_raw_messages)
{
	Panel panel;
	panel.myStatus.myIsConnected = false; // the reason to try it by hand
	static_cast<void>(panel.Step());
	zassert_false(panel.myMachine.StartManual(false), "there is no drive to control");
	zassert_true(panel.myMachine.StartManual(true));
	const Target target{panel.Step()};
	AssertOff(target);
	zassert_true(target.myIsRaw);
	zassert_equal(panel.GetState(), State::Raw);
	zassert_false(Spindle::IsIdle(panel.GetState()), "the motor may be running");
	zassert_false(panel.myMachine.Run(10));
	panel.myMachine.StopManual();
	zassert_false(panel.Step().myIsRaw);
	zassert_equal(panel.GetState(), State::Disconnected);
}

ZTEST(manual, test_raw_ends_with_the_estop_or_silence)
{
	Panel pressed;
	pressed.MakeReady();
	zassert_true(pressed.myMachine.StartManual(true));
	pressed.myStatus.myIsDisabled = false; // started by hand
	static_cast<void>(pressed.Step());
	pressed.myInputs.myIsEStopPressed = true;
	const Target target{pressed.Step()};
	AssertOff(target);
	zassert_false(target.myIsRaw);
	zassert_equal(pressed.GetState(), State::EStopped);

	Panel silent;
	silent.MakeReady();
	zassert_true(silent.myMachine.StartManual(true));
	silent.myStatus.myIsDisabled = false;
	static_cast<void>(silent.StepFor(29000));
	zassert_true(silent.myMachine.IsManual());
	static_cast<void>(silent.StepFor(2000));
	zassert_equal(silent.GetState(), State::ConsoleLost);
}

// Counted while the messages were sent by hand, which isn't a fault.
ZTEST(manual, test_raw_hides_what_happens_to_the_drive)
{
	Panel panel;
	panel.MakeReady();
	zassert_true(panel.myMachine.StartManual(true));
	++panel.myStatus.myMismatchCount;
	++panel.myStatus.myRefusalCount;
	panel.myStatus.myAlarmCode = 5U;
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Raw);
	panel.myStatus.myAlarmCode = 0U;
	panel.myMachine.StopManual();
	static_cast<void>(panel.Step());
	zassert_equal(panel.GetState(), State::Stopped);
}

// Config

namespace
{
	template <typename Change>
	bool IsValidAfter(Change aChange)
	{
		Config config{};
		aChange(config);
		return Spindle::IsValid(config);
	}
}

ZTEST(config, test_defaults_are_valid)
{
	zassert_true(Spindle::IsValid(Config{}));
}

ZTEST(config, test_speed_step)
{
	zassert_true(IsValidAfter([](Config &aConfig)
							  { aConfig.mySpeedPercentStep = 100; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.mySpeedPercentStep = 101; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.mySpeedPercentStep = 0; }));
}

ZTEST(config, test_jog_limits)
{
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myMinJogPercent = 0; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myMinJogPercent = 11; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myMaxJogPercent = 9; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myMaxJogPercent = 101; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myJogPercentStep = 0; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myMinJogSpeed = 0; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myMinJogSpeed = 5001; }));
}

ZTEST(config, test_stop_limits)
{
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myStandstillSpeed = -1; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myStandstillSpeed = 5001; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myStandstillTimeMs = 0U; }));
	zassert_false(IsValidAfter([](Config &aConfig)
							   { aConfig.myStandstillTimeMs = 5000U; }));
}

ZTEST(config, test_invalid_config_is_replaced_by_the_defaults)
{
	Config config{};
	config.mySpeedPercentStep = 0;
	config.myDefaultJogPercent = 50;
	const Machine machine{config};
	zassert_equal(machine.GetJogPercent(), 10);
}

ZTEST(config, test_valid_config_is_used)
{
	Config config{};
	config.mySpeedPercentStep = 5;
	config.myDefaultJogPercent = 50;
	Machine machine{config};
	Inputs inputs{};
	inputs.myEncoderSteps = 2;
	static_cast<void>(machine.Decide(inputs, DriveStatus{}, stepMs));
	zassert_equal(machine.GetSpeedPercent(), 10);
	zassert_equal(machine.GetJogPercent(), 50);
}

ZTEST(faults, test_unknown_selector_position_disables_the_drive)
{
	Panel panel{};
	panel.MakeRunning();
	AssertOff(panel.Select(SelectorPosition::Unknown));
	zassert_equal(panel.myMachine.GetState(), State::Interlocked);

	// The fault going away must not start the motor.
	AssertOff(panel.Select(SelectorPosition::Forward));
	zassert_equal(panel.myMachine.GetState(), State::Interlocked);
	static_cast<void>(panel.Select(SelectorPosition::Off));
	zassert_equal(panel.myMachine.GetState(), State::Stopped);
}

ZTEST(faults, test_unknown_selector_position_does_not_release_the_interlock)
{
	Panel panel{};
	AssertOff(panel.Select(SelectorPosition::Unknown));
	AssertOff(panel.Step());
	zassert_equal(panel.myMachine.GetState(), State::Interlocked);
}

ZTEST(faults, test_unknown_selector_position_ends_hold)
{
	Panel panel{};
	panel.MakeHolding();
	AssertOff(panel.Select(SelectorPosition::Unknown));
	zassert_false(panel.myMachine.IsHoldOn());
}

ZTEST(running, test_direction_is_reported)
{
	Panel panel{};
	panel.MakeReady();
	static_cast<void>(panel.Select(SelectorPosition::Reverse));
	zassert_true(panel.myMachine.IsReversed());
	static_cast<void>(panel.Select(SelectorPosition::Forward));
	zassert_false(panel.myMachine.IsReversed());
	static_cast<void>(panel.Select(SelectorPosition::Off));
	panel.myInputs.myIsJogReversePressed = true;
	static_cast<void>(panel.Step());
	zassert_equal(panel.myMachine.GetState(), State::Jogging);
	zassert_true(panel.myMachine.IsReversed());
}
