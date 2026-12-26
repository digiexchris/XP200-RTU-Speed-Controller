// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "control/drive.hpp"
#include "fakeprotocol.hpp"
#include "machine/machine.hpp"

#include <initializer_list>

using Spindle::Changes;
using Spindle::Config;
using Spindle::Drive;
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

	class Bench
	{
	public:
		Bench()
		{
			myInputs.myIsEStopPressed = false;
			myInputs.myEncoderSteps = 2; // 2% is 100 r/min
			// What a previous controller may have left behind.
			myProtocol.myParameters[FakeProtocol::speed] = 777;
			myProtocol.myParameters[FakeProtocol::enabled] = 1;
			myProtocol.myParameters[FakeProtocol::held] = 100;
		}

		void Step(std::uint32_t aCount = 1U)
		{
			for (std::uint32_t i{0}; i < aCount; ++i)
			{
				const std::uint32_t before{myProtocol.myMessageCount};
				myDrive.SetTarget(myMachine.Decide(myInputs, myDrive.GetStatus(), stepMs));
				static_cast<void>(myDrive.Step(stepMs, false)); // no message is waiting
				myInputs.myEncoderSteps = 0;
				zassert_equal(myProtocol.myMessageCount, before + 1U, "each step sends one message");
			}
		}

		void Select(SelectorPosition aPosition, std::uint32_t aCount = 10U)
		{
			myInputs.mySelector = aPosition;
			Step(aCount);
		}

		State GetState() const { return myMachine.GetState(); }

		void PressClear(std::uint32_t aCount = 20U)
		{
			myInputs.myIsAlarmClearPressed = true;
			Step(aCount);
			myInputs.myIsAlarmClearPressed = false;
			Step();
		}

		void MakeRunning()
		{
			Step(20);
			zassert_equal(GetState(), State::Stopped);
			Select(SelectorPosition::Forward);
			zassert_equal(GetState(), State::Running);
			zassert_true(myProtocol.IsEnabled());
			zassert_equal(myProtocol.GetSpeed(), 100);
		}

		FakeProtocol myProtocol{};
		Drive myDrive{myProtocol};
		Machine myMachine{Config{}};
		Inputs myInputs{};
	};
}

ZTEST_SUITE(boot, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(following, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(stop_safety, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(link, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(alarm, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(mismatch, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(raw, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(sync, nullptr, nullptr, nullptr, nullptr, nullptr);

// Boot

ZTEST(boot, test_first_message_disables_the_drive)
{
	Bench bench;
	bench.Step();
	zassert_equal(bench.myProtocol.myLast, Sent::Disable);
	zassert_false(bench.myProtocol.IsEnabled());
}

ZTEST(boot, test_clears_what_was_left_in_the_drive)
{
	Bench bench;
	bench.Step(10);
	zassert_equal(bench.myProtocol.GetSpeed(), 0);
	zassert_false(bench.myProtocol.IsHeld());
	zassert_equal(bench.GetState(), State::Stopped);
}

ZTEST(boot, test_connected_only_after_reading_speed_and_alarm)
{
	Bench bench;
	bench.myProtocol.myAlarmCode = 7U;
	for (std::uint32_t i{0}; i < 20U; ++i)
	{
		bench.Step();
		zassert_not_equal(bench.GetState(), State::Stopped, "alarm not seen yet");
	}
	zassert_equal(bench.GetState(), State::Alarm);
}

ZTEST(boot, test_connected_only_after_reading_the_maximum_speed)
{
	Bench bench;
	while (bench.myProtocol.myLastParameter != FakeProtocol::maxSpeed)
	{
		zassert_false(bench.myDrive.GetStatus().myIsConnected);
		bench.Step();
	}
	bench.Step(10);
	zassert_equal(bench.GetState(), State::Stopped);
	zassert_equal(bench.myDrive.GetStatus().myMaxSpeed, 5000);
}

// Following the state machine

ZTEST(following, test_speed_is_set_before_enabling)
{
	Bench bench;
	bench.Step(20);
	bench.myInputs.mySelector = SelectorPosition::Forward;
	while (!bench.myProtocol.IsEnabled())
	{
		bench.Step();
	}
	zassert_equal(bench.myProtocol.GetSpeed(), 100);
}

ZTEST(following, test_reverse_is_negative)
{
	Bench bench;
	bench.Step(20);
	bench.Select(SelectorPosition::Reverse);
	zassert_equal(bench.myProtocol.GetSpeed(), -100);
}

ZTEST(following, test_status_is_still_read_while_the_speed_keeps_changing)
{
	Bench bench;
	bench.MakeRunning();
	std::uint32_t readCount{0};
	for (std::uint32_t i{0}; i < 40U; ++i)
	{
		bench.myInputs.myEncoderSteps = 1;
		bench.Step();
		readCount += (bench.myProtocol.myLast == Sent::ReadAlarm) ? 1U : 0U;
	}
	zassert_true(readCount >= 6U, "%u", readCount); // half of the messages are reads, and a third of those
}

ZTEST(following, test_nothing_is_written_when_nothing_changes)
{
	Bench bench;
	bench.MakeRunning();
	for (std::uint32_t i{0}; i < 20U; ++i)
	{
		bench.Step();
		zassert_true(bench.myProtocol.myLast >= Sent::ReadSpeed);
	}
}

// Someone may change it at the drive. That must not change the speed of a running spindle.
ZTEST(following, test_new_maximum_speed_counts_from_the_next_start)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myParameters[75] = 1000;
	bench.Step(20);
	zassert_equal(bench.myProtocol.GetSpeed(), 100);
	bench.Select(SelectorPosition::Off, 40);
	bench.Select(SelectorPosition::Forward);
	zassert_equal(bench.myProtocol.GetSpeed(), 20);
}

ZTEST(following, test_normal_stop_brakes_then_disables)
{
	Bench bench;
	bench.MakeRunning();
	bench.Select(SelectorPosition::Off, 3);
	zassert_equal(bench.myProtocol.GetSpeed(), 0);
	zassert_true(bench.myProtocol.IsEnabled());
	bench.Step(30);
	zassert_false(bench.myProtocol.IsEnabled());
}

ZTEST(following, test_hold_and_release)
{
	Bench bench;
	bench.MakeRunning();
	bench.myInputs.myIsHoldPressed = true;
	bench.Select(SelectorPosition::Off, 5);
	zassert_false(bench.myProtocol.IsHeld(), "still slowing down");
	bench.Step(30);
	zassert_true(bench.myProtocol.IsHeld());
	zassert_true(bench.myProtocol.IsEnabled());

	// The clamp must be off before the spindle gets a speed.
	bench.myInputs.mySelector = SelectorPosition::Forward;
	while (bench.myProtocol.GetSpeed() == 0)
	{
		bench.Step();
	}
	zassert_false(bench.myProtocol.IsHeld());
}

// Stop

ZTEST(stop_safety, test_estop_is_the_next_message_whatever_was_happening)
{
	// Press the e-stop after every possible number of steps of a busy sequence.
	for (std::uint32_t pressAt{0}; pressAt < 120U; ++pressAt)
	{
		Bench bench;
		bench.Step(20);
		for (std::uint32_t i{0}; i < pressAt; ++i)
		{
			bench.myInputs.mySelector = (i < 40U) ? SelectorPosition::Forward : ((i < 60U) ? SelectorPosition::Off : SelectorPosition::Reverse);
			bench.myInputs.myIsHoldPressed = (i == 30U);
			bench.myInputs.myEncoderSteps = 1;
			bench.Step();
		}
		const bool wasDisabled{!bench.myProtocol.IsEnabled()};
		bench.myInputs.myIsEStopPressed = true;
		bench.Step();
		zassert_true(wasDisabled || (bench.myProtocol.myLast == Sent::Disable), "pressed at %u", pressAt);
		zassert_false(bench.myProtocol.IsEnabled(), "pressed at %u", pressAt);
		bench.Step(5);
		zassert_equal(bench.myProtocol.GetSpeed(), 0, "pressed at %u", pressAt);
		zassert_false(bench.myProtocol.IsHeld(), "pressed at %u", pressAt);
	}
}

ZTEST(stop_safety, test_failed_stop_is_repeated_until_confirmed)
{
	Bench bench;
	bench.MakeRunning();
	bench.myInputs.myIsEStopPressed = true;
	bench.myProtocol.myIsConnected = false;
	for (std::uint32_t i{0}; i < 50U; ++i)
	{
		bench.Step();
		zassert_equal(bench.myProtocol.myLast, Sent::Disable);
	}
	bench.myProtocol.myIsConnected = true;
	bench.Step();
	zassert_false(bench.myProtocol.IsEnabled());
}

ZTEST(stop_safety, test_unconfirmed_enable_is_followed_by_a_stop)
{
	// The drive was enabled, but its reply got lost. A stop must still be sent.
	Bench bench;
	bench.Step(20);
	bench.myProtocol.myIsReplyLost = true;
	bench.myInputs.mySelector = SelectorPosition::Forward;
	bench.Step(3);
	bench.myProtocol.myIsReplyLost = false;
	while (!bench.myProtocol.IsEnabled())
	{
		bench.Step();
		bench.myProtocol.myIsReplyLost = (bench.myProtocol.myLast == Sent::Speed);
	}
	bench.myProtocol.myIsReplyLost = false;
	bench.myInputs.myIsEStopPressed = true;
	bench.Step();
	zassert_equal(bench.myProtocol.myLast, Sent::Disable);
	zassert_false(bench.myProtocol.IsEnabled());
}

// Link

ZTEST(link, test_two_missed_replies_do_not_stop_the_spindle)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myIsConnected = false;
	bench.Step(2);
	bench.myProtocol.myIsConnected = true;
	bench.Step(20);
	zassert_equal(bench.GetState(), State::Running);
	zassert_true(bench.myProtocol.IsEnabled());
}

ZTEST(link, test_lost_link_disables_and_does_not_restart)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myIsConnected = false;
	bench.Step(5);
	zassert_equal(bench.GetState(), State::Disconnected);
	zassert_false(bench.myDrive.GetStatus().myIsConnected);
	bench.myProtocol.myIsConnected = true;
	bench.Step(50);
	zassert_equal(bench.GetState(), State::Interlocked);
	zassert_false(bench.myProtocol.IsEnabled());
}

ZTEST(link, test_everything_is_sent_again_after_the_drive_was_off)
{
	Bench bench;
	bench.Step(20);
	bench.myProtocol.myIsConnected = false;
	bench.Step(5);
	bench.myProtocol.myIsConnected = true;
	bench.myProtocol.myParameters[137] = 777;
	bench.myProtocol.myParameters[98] = 1;
	bench.myProtocol.myParameters[121] = 100;
	bench.Step(20);
	zassert_equal(bench.GetState(), State::Stopped);
	zassert_equal(bench.myProtocol.GetSpeed(), 0);
	zassert_false(bench.myProtocol.IsEnabled());
	zassert_false(bench.myProtocol.IsHeld());
}

ZTEST(link, test_refused_writes_stop_the_spindle)
{
	// The drive answers, but doesn't do what it is told.
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myIsRefusingWrites = true;
	bench.myInputs.myEncoderSteps = 1;
	bench.Step(20);
	zassert_equal(bench.GetState(), State::Refused);
	zassert_true(bench.myDrive.GetStatus().myIsConnected, "the status is still read");
	zassert_false(bench.myDrive.GetStatus().myIsDisabled);
	bench.myProtocol.myIsRefusingWrites = false;
	bench.Step(20);
	zassert_false(bench.myProtocol.IsEnabled());
	zassert_equal(bench.GetState(), State::Refused);
	bench.Select(SelectorPosition::Off);
	bench.PressClear();
	zassert_equal(bench.GetState(), State::Stopped);
}

ZTEST(link, test_one_refusal_is_sent_again)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myIsRefusingWrites = true;
	bench.myInputs.myEncoderSteps = 1;
	while (bench.myProtocol.myLast != Sent::Speed)
	{
		bench.Step();
	}
	bench.myProtocol.myIsRefusingWrites = false;
	bench.Step(10);
	zassert_equal(bench.GetState(), State::Running);
	zassert_equal(bench.myProtocol.GetSpeed(), 150);
}

ZTEST(link, test_nothing_starts_until_the_target_was_off)
{
	Bench bench;
	bench.MakeRunning();
	Target target{};
	target.myIsEnabled = true;
	target.mySpeed = 100;
	const std::uint32_t lossCount{bench.myDrive.GetStatus().myLossCount};
	bench.myProtocol.myIsConnected = false;
	for (std::uint32_t i{0}; i < 5U; ++i)
	{
		bench.myDrive.SetTarget(target);
		static_cast<void>(bench.myDrive.Step(stepMs, false));
	}
	zassert_equal(bench.myDrive.GetStatus().myLossCount, lossCount + 1U);
	bench.myProtocol.myIsConnected = true;
	for (std::uint32_t i{0}; i < 50U; ++i)
	{
		bench.myDrive.SetTarget(target); // it doesn't know yet what happened
		static_cast<void>(bench.myDrive.Step(stepMs, false));
	}
	zassert_false(bench.myProtocol.IsEnabled());
	bench.myDrive.SetTarget(Target{});
	bench.myDrive.SetTarget(target);
	static_cast<void>(bench.myDrive.Step(stepMs, false));
	static_cast<void>(bench.myDrive.Step(stepMs, false));
	static_cast<void>(bench.myDrive.Step(stepMs, false));
	static_cast<void>(bench.myDrive.Step(stepMs, false));
	zassert_true(bench.myProtocol.IsEnabled());
}

// The panel's thread may hang.
ZTEST(stop_safety, test_old_target_disables_the_drive)
{
	Bench bench;
	bench.MakeRunning();
	for (std::uint32_t time{0}; time < 190U; time += stepMs)
	{
		static_cast<void>(bench.myDrive.Step(stepMs, false));
	}
	zassert_true(bench.myProtocol.IsEnabled());
	static_cast<void>(bench.myDrive.Step(stepMs, false));
	static_cast<void>(bench.myDrive.Step(stepMs, false));
	zassert_false(bench.myProtocol.IsEnabled());
	bench.Step(50);
	zassert_equal(bench.GetState(), State::Interlocked, "it doesn't start again by itself");
	zassert_false(bench.myProtocol.IsEnabled());
}

ZTEST(link, test_status_shows_what_the_drive_reports)
{
	Bench bench;
	bench.Step(20);
	bench.Select(SelectorPosition::Reverse, 20);
	zassert_equal(bench.myDrive.GetStatus().mySpeed, -100);
	zassert_true(bench.myDrive.GetStatus().myIsConnected);
}

// Alarm

ZTEST(alarm, test_alarm_disables_and_button_clears_it)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myAlarmCode = 5U;
	bench.Step(10);
	zassert_equal(bench.GetState(), State::Alarm);
	zassert_false(bench.myProtocol.IsEnabled());

	bench.Select(SelectorPosition::Off);
	bench.PressClear();
	zassert_equal(bench.myProtocol.myAlarmCode, 0);
	zassert_equal(bench.GetState(), State::Stopped);
}

ZTEST(alarm, test_one_press_sends_one_clear)
{
	Bench bench;
	bench.Step(20);
	bench.myProtocol.myAlarmCode = 5U;
	bench.Step(10);
	bench.myProtocol.myIsRefusingWrites = true; // the cause is still there
	bench.myInputs.myIsAlarmClearPressed = true;
	std::uint32_t clearCount{0};
	for (std::uint32_t i{0}; i < 20U; ++i)
	{
		bench.Step();
		clearCount += (bench.myProtocol.myLast == Sent::ClearAlarm) ? 1U : 0U;
	}
	zassert_equal(clearCount, 1U);
	zassert_equal(bench.GetState(), State::Alarm, "a refused clear is not a lost link");
}

// Someone else, such as at the drive's front panel, changes what the controller had set

ZTEST(mismatch, test_disabled_at_the_drive_is_a_fault)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myParameters[98] = 0;
	for (std::uint32_t i{0}; i < 50U; ++i)
	{
		bench.Step();
		zassert_not_equal(bench.myProtocol.myLast, Sent::Enable, "it must not start again by itself");
	}
	zassert_equal(bench.GetState(), State::Mismatch);
	zassert_equal(bench.myProtocol.GetSpeed(), 0);
}

ZTEST(mismatch, test_changed_speed_is_a_fault)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.myParameters[137] = 3000;
	bench.Step(10);
	zassert_equal(bench.GetState(), State::Mismatch);
	zassert_false(bench.myProtocol.IsEnabled());
	zassert_equal(bench.myProtocol.GetSpeed(), 0);
}

ZTEST(mismatch, test_enabled_at_the_drive_is_undone_with_the_next_message)
{
	Bench bench;
	bench.Step(20);
	zassert_equal(bench.GetState(), State::Stopped);
	bench.myProtocol.myParameters[98] = 1;
	std::uint32_t count{0};
	while ((bench.myProtocol.myLast != Sent::Read) || (bench.myProtocol.myLastParameter != FakeProtocol::enabled))
	{
		bench.Step();
		++count;
		zassert_true(count < 15U, "it takes too long to notice");
	}
	bench.Step();
	zassert_equal(bench.myProtocol.myLast, Sent::Disable);
	zassert_false(bench.myProtocol.IsEnabled());
	zassert_equal(bench.GetState(), State::Mismatch);
}

ZTEST(mismatch, test_enabled_during_an_estop_is_undone)
{
	Bench bench;
	bench.MakeRunning();
	bench.myInputs.myIsEStopPressed = true;
	bench.Step(20);
	bench.myProtocol.myParameters[98] = 1;
	bench.Step(15);
	zassert_false(bench.myProtocol.IsEnabled());
	zassert_equal(bench.GetState(), State::EStopped);
	bench.myInputs.myIsEStopPressed = false;
	bench.Step(20);
	bench.Select(SelectorPosition::Off);
	bench.PressClear();
	zassert_equal(bench.GetState(), State::Mismatch, "still shown afterwards");
}

ZTEST(mismatch, test_runs_again_after_clearing_it_and_the_switch_at_off)
{
	Bench bench;
	bench.MakeRunning();
	bench.myProtocol.Restart(); // off and on again, too fast to count as disconnected
	bench.Step(20);
	zassert_equal(bench.GetState(), State::Mismatch);
	bench.Select(SelectorPosition::Off);
	bench.PressClear();
	zassert_equal(bench.GetState(), State::Stopped);
	zassert_false(bench.myProtocol.IsEnabled());
	bench.Select(SelectorPosition::Forward);
	zassert_equal(bench.GetState(), State::Running);
	zassert_true(bench.myProtocol.IsEnabled());
}

// The controller doesn't know whether the drive has the new speed, so it sends it again.
ZTEST(mismatch, test_unconfirmed_write_is_no_mismatch)
{
	Bench bench;
	bench.MakeRunning();
	bench.myInputs.myEncoderSteps = 1;
	bench.myProtocol.myIsReplyLost = true;
	bench.Step(3);
	bench.myProtocol.myIsReplyLost = false;
	bench.Step(30);
	zassert_equal(bench.GetState(), State::Running);
	zassert_equal(bench.myProtocol.GetSpeed(), 150);
}

ZTEST(mismatch, test_none_while_the_controller_changes_things)
{
	Bench bench;
	bench.Step(20);
	for (std::uint32_t i{0}; i < 600U; ++i)
	{
		bench.myInputs.mySelector = ((i / 100U) % 2U) == 0U ? SelectorPosition::Forward : SelectorPosition::Off;
		bench.myInputs.myIsHoldPressed = (i % 70U) == 0U;
		bench.myInputs.myEncoderSteps = ((i % 7U) == 0U) ? 1 : 0;
		bench.Step();
		zassert_not_equal(bench.GetState(), State::Mismatch, "step %u", i);
	}
}

// Messages by hand

ZTEST(raw, test_waiting_message_takes_turns_with_the_status)
{
	Bench bench;
	bench.Step(20);
	std::uint32_t turnCount{0};
	for (std::uint32_t i{0}; i < 20U; ++i)
	{
		bench.myDrive.SetTarget(Target{});
		const std::uint32_t before{bench.myProtocol.myMessageCount};
		const bool isTurn{bench.myDrive.Step(stepMs, true)};
		zassert_equal(bench.myProtocol.myMessageCount, isTurn ? before : (before + 1U));
		turnCount += isTurn ? 1U : 0U;
	}
	zassert_equal(turnCount, 10U);
}

ZTEST(raw, test_drive_is_left_alone)
{
	Bench bench;
	bench.Step(20);
	Target target{};
	target.myIsRaw = true;
	const std::uint32_t before{bench.myProtocol.myMessageCount};
	for (std::uint32_t i{0}; i < 20U; ++i)
	{
		bench.myDrive.SetTarget(target);
		zassert_false(bench.myDrive.Step(stepMs, false));
		zassert_true(bench.myDrive.Step(stepMs, true));
	}
	zassert_equal(bench.myProtocol.myMessageCount, before);
	zassert_true(bench.myDrive.GetStatus().myIsDisabled);

	Spindle::Message enable{{0U, 98U, 0U, 1U}, 4U, 0x06U};
	zassert_true(bench.myDrive.Exchange(enable));
	zassert_false(bench.myDrive.GetStatus().myIsDisabled);

	bench.myDrive.SetTarget(Target{});
	static_cast<void>(bench.myDrive.Step(stepMs, true));
	zassert_equal(bench.myProtocol.myLast, Sent::Disable, "first of all");
	zassert_false(bench.myDrive.GetStatus().myIsConnected, "anything may have changed");
}

ZTEST(raw, test_old_target_ends_it)
{
	Bench bench;
	bench.Step(20);
	Target target{};
	target.myIsRaw = true;
	bench.myDrive.SetTarget(target);
	Spindle::Message enable{{0U, 98U, 0U, 1U}, 4U, 0x06U};
	zassert_true(bench.myDrive.Exchange(enable));
	for (std::uint32_t time{0}; time < 250U; time += stepMs)
	{
		static_cast<void>(bench.myDrive.Step(stepMs, false));
	}
	zassert_false(bench.myProtocol.IsEnabled());
}

// New parameters

namespace
{
	constexpr std::uint16_t marker{153U};

	class SyncBench
	{
	public:
		SyncBench()
		{
			myProtocol.myParameters[marker] = 50;
			myProtocol.myParameters[60] = 100;
			myProtocol.myStored = myProtocol.myParameters;
			Step(20);
			zassert_true(myDrive.GetStatus().myIsConnected);
		}

		void Step(std::uint32_t aCount, bool anIsAllowed = true)
		{
			for (std::uint32_t i{0}; i < aCount; ++i)
			{
				Target target{};
				target.myIsSyncAllowed = anIsAllowed;
				myDrive.SetTarget(target);
				static_cast<void>(myDrive.Step(stepMs, false));
			}
		}

		static Changes MakeChanges(std::initializer_list<Spindle::Change> someChanges)
		{
			Changes changes{};
			for (const Spindle::Change &change : someChanges)
			{
				changes.myChanges[changes.myCount] = change;
				++changes.myCount;
			}
			changes.myMarker = 50;
			changes.myIsPending = true;
			return changes;
		}

		SyncState GetSync() const { return myDrive.GetStatus().mySync; }

		// Long enough for the drive to store them too.
		SyncState Finish()
		{
			Step(700);
			return GetSync();
		}

		FakeProtocol myProtocol{};
		Drive myDrive{myProtocol};
	};
}

ZTEST(sync, test_parameters_are_written_and_stored)
{
	SyncBench bench;
	zassert_equal(bench.GetSync(), SyncState::None);
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}, {75U, 3000, 5000}}));
	zassert_equal(bench.GetSync(), SyncState::Working);
	bench.Step(50);
	zassert_equal(bench.GetSync(), SyncState::Working, "the drive is still storing them");
	const std::uint32_t before{bench.myProtocol.myMessageCount};
	bench.Step(100);
	zassert_equal(bench.myProtocol.myMessageCount, before, "it is left alone meanwhile");
	zassert_equal(bench.Finish(), SyncState::Done);
	zassert_equal(bench.myProtocol.myStored[60], 250);
	zassert_equal(bench.myProtocol.myStored[75], 3000);
	zassert_equal(bench.myProtocol.myStoreCount, 1U);
	zassert_equal(bench.myDrive.GetStatus().myMaxSpeed, 3000, "read again");
	zassert_false(bench.myDrive.GetStatus().myIsRestartNeeded);
}

ZTEST(sync, test_right_parameters_are_not_written)
{
	SyncBench bench;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 100, 100}}));
	for (std::uint32_t i{0}; i < 100U; ++i)
	{
		bench.Step(1);
		zassert_not_equal(bench.myProtocol.myLast, Sent::Write);
	}
	zassert_equal(bench.GetSync(), SyncState::Done);
	zassert_equal(bench.myProtocol.myStoreCount, 0U, "that would wear the drive's memory");
}

// The power may have failed after writing them, but before storing.
ZTEST(sync, test_resumed_changes_are_always_stored)
{
	SyncBench bench;
	Changes changes{SyncBench::MakeChanges({{60U, 250, 100}})};
	changes.myIsResumed = true;
	bench.myProtocol.myParameters[60] = 250;
	bench.myDrive.Synchronize(changes);
	zassert_equal(bench.Finish(), SyncState::Done);
	zassert_equal(bench.myProtocol.myStored[60], 250);
}

ZTEST(sync, test_nothing_happens_without_permission)
{
	SyncBench bench;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}}));
	bench.Step(100, false);
	zassert_equal(bench.myProtocol.myParameters[60], 100);
	zassert_equal(bench.GetSync(), SyncState::Working);
	zassert_equal(bench.Finish(), SyncState::Done);
}

ZTEST(sync, test_nothing_dangerous_is_stored)
{
	SyncBench bench;
	bench.myProtocol.myParameters[FakeProtocol::speed] = 0;
	Target running{};
	running.myIsEnabled = true;
	running.mySpeed = 1000;
	running.myIsPositionHeld = true;
	for (std::uint32_t i{0}; i < 20U; ++i)
	{
		bench.myDrive.SetTarget(running);
		static_cast<void>(bench.myDrive.Step(stepMs, false));
	}
	zassert_true(bench.myProtocol.IsEnabled());
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}}));
	zassert_equal(bench.Finish(), SyncState::Done);
	zassert_equal(bench.myProtocol.myStored[FakeProtocol::enabled], 0);
	zassert_equal(bench.myProtocol.myStored[FakeProtocol::speed], 0);
	zassert_equal(bench.myProtocol.myStored[FakeProtocol::held], 0);
}

ZTEST(sync, test_refused_parameter_is_named_after_three_tries)
{
	SyncBench bench;
	bench.myProtocol.myRefusedParameter = 75U;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}, {75U, 3000, 5000}, {61U, 7, 0}}));
	std::uint32_t tries{0};
	for (std::uint32_t i{0}; i < 200U; ++i)
	{
		bench.Step(1);
		tries += ((bench.myProtocol.myLast == Sent::Write) && (bench.myProtocol.myLastParameter == 75U)) ? 1U : 0U;
	}
	zassert_equal(tries, 3U);
	zassert_equal(bench.GetSync(), SyncState::Failed);
	zassert_equal(bench.myDrive.GetStatus().mySyncParameter, 75U);
	zassert_equal(bench.myProtocol.myStoreCount, 0U);
	zassert_equal(bench.myDrive.GetStatus().myRefusalCount, 0U, "it still follows the panel");

	bench.myProtocol.myRefusedParameter = 0U;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}, {75U, 3000, 5000}, {61U, 7, 0}}));
	zassert_equal(bench.Finish(), SyncState::Done, "another try");
	zassert_equal(bench.myProtocol.myStored[61], 7);
}

ZTEST(sync, test_starts_again_after_a_lost_connection)
{
	for (std::uint32_t after{1U}; after < 40U; ++after)
	{
		SyncBench bench;
		bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}, {61U, 7, 0}}));
		bench.Step(after);
		bench.myProtocol.Restart(); // the drive lost its power
		bench.myProtocol.myIsConnected = false;
		bench.Step(600);
		zassert_true((bench.GetSync() == SyncState::Working) || (bench.GetSync() == SyncState::Done), "after %u", after);
		bench.myProtocol.myIsConnected = true;
		zassert_equal(bench.Finish(), SyncState::Done, "after %u", after);
		zassert_equal(bench.myProtocol.myStored[60], 250, "after %u", after);
		zassert_equal(bench.myProtocol.myStored[61], 7, "after %u", after);
	}
}

// Whether the drive has been switched off and on

ZTEST(sync, test_restart_is_noticed)
{
	SyncBench bench;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{38U, 7, 6}}));
	zassert_equal(bench.Finish(), SyncState::Done);
	zassert_true(bench.myDrive.GetStatus().myIsRestartNeeded);
	bench.Step(200);
	zassert_true(bench.myDrive.GetStatus().myIsRestartNeeded);
	zassert_equal(bench.myProtocol.myStored[marker], 50, "the marker isn't stored");
	zassert_not_equal(bench.myProtocol.myParameters[marker], 50);

	// A cable that was unplugged is no restart.
	bench.myProtocol.myIsConnected = false;
	bench.Step(20);
	bench.myProtocol.myIsConnected = true;
	bench.Step(50);
	zassert_true(bench.myDrive.GetStatus().myIsRestartNeeded);

	bench.myProtocol.myIsConnected = false;
	bench.Step(20);
	bench.myProtocol.Restart();
	bench.myProtocol.myIsConnected = true;
	bench.Step(50);
	zassert_true(bench.myDrive.GetStatus().myIsConnected);
	zassert_false(bench.myDrive.GetStatus().myIsRestartNeeded);
	zassert_equal(bench.myProtocol.myParameters[marker], 50);
}

ZTEST(sync, test_marker_is_never_stored)
{
	SyncBench bench;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{38U, 7, 6}}));
	zassert_equal(bench.Finish(), SyncState::Done);
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}})); // needs no restart itself
	zassert_equal(bench.Finish(), SyncState::Done);
	zassert_equal(bench.myProtocol.myStored[marker], 50);
	zassert_equal(bench.myProtocol.myStored[60], 250);
	zassert_true(bench.myDrive.GetStatus().myIsRestartNeeded, "still, for the first change");
}

ZTEST(sync, test_marker_parameter_can_be_changed_too)
{
	SyncBench bench;
	Changes changes{SyncBench::MakeChanges({{marker, 80, 50}, {38U, 7, 6}})};
	bench.myDrive.Synchronize(changes);
	zassert_equal(bench.Finish(), SyncState::Done);
	zassert_equal(bench.myProtocol.myStored[marker], 80);
	zassert_true(bench.myDrive.GetStatus().myIsRestartNeeded);
	bench.myProtocol.Restart();
	bench.Step(50);
	zassert_false(bench.myDrive.GetStatus().myIsRestartNeeded);
}

// The panel can lose its power too.
ZTEST(sync, test_panel_remembers_that_a_restart_is_needed)
{
	SyncBench bench;
	Changes changes{SyncBench::MakeChanges({})};
	changes.myIsPending = false;
	changes.myIsRestartNeeded = true;
	bench.myProtocol.myParameters[marker] = 51; // from before
	bench.myDrive.Synchronize(changes);
	bench.Step(50, false);
	zassert_equal(bench.GetSync(), SyncState::None);
	zassert_true(bench.myDrive.GetStatus().myIsRestartNeeded);
	bench.myProtocol.Restart();
	bench.Step(50, false);
	zassert_false(bench.myDrive.GetStatus().myIsRestartNeeded);
}

// If the drive doesn't do what we expect with the marker.
ZTEST(sync, test_someone_can_say_that_it_has_restarted)
{
	SyncBench bench;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{38U, 7, 6}}));
	zassert_equal(bench.Finish(), SyncState::Done);
	bench.myDrive.AcceptRestart();
	bench.Step(20, false);
	zassert_false(bench.myDrive.GetStatus().myIsRestartNeeded);
	zassert_equal(bench.myProtocol.myParameters[marker], 50);
}

ZTEST(sync, test_nobody_sees_the_marker)
{
	SyncBench bench;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{38U, 7, 6}}));
	zassert_equal(bench.Finish(), SyncState::Done);
	Spindle::Message message{{0U, 150U, 0U, 8U}, 4U, 0x03U};
	zassert_true(bench.myDrive.Exchange(message));
	zassert_equal(message.myData[8], 50, "the fourth value");
}

// Some drives may not have it. That must not keep anyone from changing the rest.
ZTEST(sync, test_works_without_the_marker)
{
	SyncBench bench;
	bench.myProtocol.myMissingParameter = marker;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{38U, 7, 6}}));
	zassert_equal(bench.Finish(), SyncState::Done);
	zassert_equal(bench.myProtocol.myStored[38], 7);
	zassert_true(bench.myDrive.GetStatus().myIsRestartNeeded, "until someone says that it has restarted");
	zassert_equal(bench.myDrive.GetStatus().myLossCount, 0U);
	bench.myDrive.AcceptRestart();
	bench.Step(20, false);
	zassert_false(bench.myDrive.GetStatus().myIsRestartNeeded);
}

ZTEST(sync, test_refused_store_is_nobodys_fault)
{
	SyncBench bench;
	bench.myProtocol.myIsRefusingStore = true;
	bench.myDrive.Synchronize(SyncBench::MakeChanges({{60U, 250, 100}}));
	zassert_equal(bench.Finish(), SyncState::Failed);
	zassert_equal(bench.myDrive.GetStatus().mySyncParameter, 0U, "no parameter in particular");
}
