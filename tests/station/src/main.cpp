// SPDX-License-Identifier: MIT

// The control loop and the drive have threads of their own here, as in the firmware. The
// tests are the other threads.

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include "../../common/fakeprotocol.hpp"
#include "service/drivetask.hpp"
#include "service/station.hpp"

#include <cstring>
#include <initializer_list>
#include <optional>

using Spindle::Advice;
using Spindle::Answer;
using Spindle::Changes;
using Spindle::DriveTask;
using Spindle::Gears;
using Spindle::Message;
using Spindle::Order;
using Spindle::Pins;
using Spindle::Port;
using Spindle::Snapshot;
using Spindle::State;
using Spindle::Station;
using Spindle::View;

namespace
{
	constexpr std::int32_t passMs{10};
	constexpr std::uint16_t marker{153U};

	class FakeStore final : public Spindle::ChangeStore
	{
	public:
		Changes Load() override { return myChanges; }
		bool Save(const Changes &someChanges) override
		{
			if (myIsBroken)
			{
				return false;
			}
			myChanges = someChanges;
			++mySaveCount;
			return true;
		}

		Changes myChanges{};
		std::uint32_t mySaveCount{0U};
		bool myIsBroken{false};
	};

	Gears MakeGears()
	{
		return Spindle::ParseGears("3,5,0\nLow,1,2\nHigh,2,1\n").value_or(Gears{});
	}

	K_THREAD_STACK_DEFINE(controlStack, 16384);
	K_THREAD_STACK_DEFINE(driveStack, 16384);
	k_thread controlThread;
	k_thread driveThread;
	Port port{};
	Pins pins{};
	View shown{};
	std::optional<FakeProtocol> protocol{};
	FakeStore store{};
	k_tid_t lastSender{nullptr};
	std::int32_t replyTimeMs{0};
	bool isEnding{false};
	bool isPanelStuck{false};

	void Control(void *aTask, void *, void *)
	{
		Station station{*static_cast<DriveTask *>(aTask), port, store, MakeGears(), 1U};
		std::int64_t last{k_uptime_get()};
		while (!isEnding)
		{
			const std::uint32_t elapsedMs{static_cast<std::uint32_t>(k_uptime_delta(&last))};
			if (!isPanelStuck)
			{
				shown = station.Step(pins, elapsedMs);
			}
			k_msleep(passMs);
		}
	}

	void RunDrive(void *aTask, void *, void *)
	{
		std::int64_t last{k_uptime_get()};
		while (!isEnding)
		{
			static_cast<DriveTask *>(aTask)->Step(static_cast<std::uint32_t>(k_uptime_delta(&last)));
			k_msleep(5);
		}
	}

	std::optional<DriveTask> driveTask{};

	// Without a new drive or store: only the panel starts again.
	void Start()
	{
		isEnding = false;
		driveTask.emplace(protocol.value(), port.GetMessages());
		k_thread_create(&driveThread, driveStack, K_THREAD_STACK_SIZEOF(driveStack), RunDrive, &driveTask.value(), nullptr, nullptr, -2, 0, K_NO_WAIT);
		k_thread_create(&controlThread, controlStack, K_THREAD_STACK_SIZEOF(controlStack), Control, &driveTask.value(), nullptr, nullptr, 0, 0, K_NO_WAIT);
		k_msleep(500);
	}

	void Stop()
	{
		isEnding = true;
		k_thread_join(&controlThread, K_FOREVER);
		k_thread_join(&driveThread, K_FOREVER);
	}

	void Before(void *)
	{
		protocol.emplace();
		protocol->myParameters[marker] = 50;
		protocol->myParameters[60] = 100;
		protocol->myStored = protocol->myParameters;
		protocol->myHook = []
		{
			lastSender = k_current_get();
			if (replyTimeMs > 0)
			{
				k_msleep(replyTimeMs);
			}
		};
		store.myChanges = Changes{};
		store.mySaveCount = 0U;
		store.myIsBroken = false;
		pins = Pins{};
		pins.myIsEStopOpen = false;
		isPanelStuck = false;
		replyTimeMs = 0;
		Start();
	}

	void After(void *) { Stop(); }

	Message MakeRead(std::uint8_t aParameter)
	{
		Message message{};
		message.myCode = 0x03U;
		message.myData = {0U, aParameter, 0U, 1U};
		message.myLength = 4U;
		return message;
	}

	Message MakeWrite(std::uint8_t aParameter, std::uint8_t aValue)
	{
		Message message{MakeRead(aParameter)};
		message.myCode = 0x06U;
		message.myData[3] = aValue;
		return message;
	}

	Changes MakeChanges(std::initializer_list<Spindle::Change> someChanges)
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

	// How long a condition takes to become true, or -1.
	template <typename Condition>
	std::int64_t WaitFor(Condition aCondition, std::int32_t aMaxMs)
	{
		const std::int64_t start{k_uptime_get()};
		while (!aCondition())
		{
			if ((k_uptime_get() - start) > aMaxMs)
			{
				return -1;
			}
			k_msleep(1);
		}
		return k_uptime_get() - start;
	}

	bool IsState(State aState) { return shown.myState == aState; }

	void SetSwitchForward(bool anIsForward)
	{
		pins.myIsForwardClosed = anIsForward;
		k_msleep(200);
	}
}

ZTEST_SUITE(station, nullptr, nullptr, Before, After, nullptr);
ZTEST_SUITE(saving, nullptr, nullptr, Before, After, nullptr);

ZTEST(station, test_panel_runs_the_spindle)
{
	zassert_equal(shown.myState, State::Stopped);
	pins.myEncoderCount = 20;
	k_msleep(30);
	SetSwitchForward(true);
	zassert_equal(shown.myState, State::Running);
	zassert_true(protocol->IsEnabled());
	zassert_equal(protocol->GetSpeed(), 1000, "the gears don't change what the drive gets");
	zassert_equal(shown.mySelectedSpeed, 300, "1000 * 3/5 * 1/2");
	zassert_equal(shown.mySpeed, 300);
	zassert_equal(shown.mySpeedPercent, 20);

	pins.myIsEStopOpen = true;
	k_msleep(40);
	zassert_false(protocol->IsEnabled());
}

ZTEST(station, test_alarm_clear_and_both_jog_buttons_show_the_network)
{
	Spindle::NetworkStatus network{};
	network.myMode = Spindle::NetworkMode::Joined;
	network.myAddress = {10U, 0U, 0U, 12U};
	port.Publish(network);
	k_msleep(30);
	zassert_true(port.GetSnapshot().myNetwork == network);
	zassert_false(shown.myNetwork.has_value());

	pins.myIsAlarmClearClosed = true;
	k_msleep(50);
	pins.myIsJogForwardClosed = true;
	k_msleep(50);
	zassert_false(shown.myNetwork.has_value());
	pins.myIsJogReverseClosed = true;
	k_msleep(50);
	zassert_true(shown.myNetwork.has_value());
	zassert_true(shown.myNetwork.value() == network);
	zassert_equal(shown.myState, State::Stopped, "the motor stays off");

	pins.myIsJogReverseClosed = false;
	k_msleep(50);
	zassert_false(shown.myNetwork.has_value(), "until one of them is released");
	zassert_equal(shown.myState, State::Stopped);
}

ZTEST(station, test_messages_are_sent_by_the_drives_thread)
{
	replyTimeMs = 20;
	Message message{MakeRead(60U)};
	std::uint32_t timeUs{0U};
	zassert_equal(port.Ask(message, timeUs), Answer::Reply);
	zassert_equal(message.myData[2], 100);
	zassert_equal(lastSender, &driveThread);
	zassert_between_inclusive(timeUs, 19000U, 40000U, "%u", timeUs);
}

ZTEST(station, test_message_rules)
{
	std::uint32_t timeUs{0U};
	Message write{MakeWrite(75U, 100U)};
	zassert_equal(port.Ask(write, timeUs), Answer::NeedsRaw);
	Message forbidden{MakeRead(1U)};
	forbidden.myCode = 0x42U;
	zassert_equal(port.Ask(forbidden, timeUs), Answer::Forbidden);
	zassert_equal(protocol->myParameters[75], 5000);
}

ZTEST(station, test_no_reply)
{
	protocol->myIsConnected = false;
	Message message{MakeRead(60U)};
	std::uint32_t timeUs{0U};
	zassert_equal(port.Ask(message, timeUs), Answer::NoReply);
}

ZTEST(station, test_drive_that_cannot_be_reached_yet)
{
	Stop();
	protocol->myIsOpen = false;
	protocol->myMessageCount = 0U;
	Start();
	zassert_equal(shown.myState, State::Disconnected);
	zassert_equal(protocol->myMessageCount, 0U);
	protocol->myIsOpen = true;
	k_msleep(1500);
	zassert_equal(shown.myState, State::Stopped);
}

// The panel stays quick, however slow the drive is.
ZTEST(station, test_slow_drive_does_not_hold_up_the_panel)
{
	replyTimeMs = 90;
	pins.myEncoderCount = 20;
	const std::int64_t timeMs{WaitFor([]
									  { return shown.mySpeedPercent == 20; }, 1000)};
	zassert_between_inclusive(timeMs, 0, 15, "%d", static_cast<int>(timeMs));
	k_msleep(1000);
	zassert_true(port.GetSnapshot().myLongestPassMs < 10U, "%u", port.GetSnapshot().myLongestPassMs);
}

// A stop waits for the message that is on its way, but for no other.
ZTEST(station, test_stop_goes_before_everything_else)
{
	pins.myEncoderCount = 20;
	SetSwitchForward(true);
	zassert_true(protocol->IsEnabled());
	replyTimeMs = 50;
	for (std::int32_t delayMs{0}; delayMs < 60; delayMs += 7)
	{
		pins.myIsEStopOpen = false;
		pins.myIsForwardClosed = false;
		k_msleep(500);
		pins.myIsAlarmClearClosed = true;
		k_msleep(100);
		pins.myIsAlarmClearClosed = false;
		k_msleep(500 + delayMs);
		pins.myIsForwardClosed = true;
		zassert_true(WaitFor([]
							 { return protocol->IsEnabled(); }, 2000) >= 0);
		pins.myIsEStopOpen = true;
		const std::int64_t timeMs{WaitFor([]
										  { return !protocol->IsEnabled(); }, 1000)};
		zassert_between_inclusive(timeMs, 0, 130, "%d", static_cast<int>(timeMs));
	}
}

ZTEST(station, test_stuck_panel_stops_the_spindle)
{
	pins.myEncoderCount = 20;
	SetSwitchForward(true);
	zassert_true(protocol->IsEnabled());
	isPanelStuck = true;
	k_msleep(260);
	zassert_false(protocol->IsEnabled());

	isPanelStuck = false;
	k_msleep(500);
	zassert_false(protocol->IsEnabled(), "the switch is still at Fwd");
	zassert_equal(shown.myState, State::Interlocked);
	SetSwitchForward(false);
	SetSwitchForward(true);
	zassert_true(protocol->IsEnabled());
}

ZTEST(station, test_what_took_too_long_is_not_done_later)
{
	isPanelStuck = true;
	k_msleep(20);
	const std::int64_t start{k_uptime_get()};
	zassert_false(port.Give(Order::StartSetup, 0));
	zassert_between_inclusive(k_uptime_get() - start, 500, 2000);
	isPanelStuck = false;
	k_msleep(200);
	zassert_false(IsState(State::Setup));
	zassert_true(port.Give(Order::StartSetup, 0), "works again");
}

ZTEST(station, test_setup)
{
	zassert_true(port.Give(Order::StartSetup, 0));
	k_msleep(50);
	zassert_equal(port.GetSnapshot().myView.myState, State::Setup);
	SetSwitchForward(true);
	zassert_false(protocol->IsEnabled());
	zassert_true(port.Give(Order::StopSetup, 0));
	k_msleep(50);
	zassert_true(IsState(State::Interlocked));
	zassert_false(port.Give(Order::StartSetup, 0), "the switch isn't at Off");
}

ZTEST(station, test_setup_lasts_while_someone_uses_it)
{
	zassert_true(port.Give(Order::StartSetup, 0));
	std::uint32_t timeUs{0U};
	for (int i{0}; i < 4; ++i)
	{
		Message message{MakeRead(60U)};
		k_msleep(40000);
		zassert_true(IsState(State::Setup));
		zassert_equal(port.Ask(message, timeUs), Answer::Reply);
	}
	k_msleep(61000);
	zassert_true(IsState(State::Stopped));
}

ZTEST(station, test_console_runs_the_spindle)
{
	zassert_false(port.Give(Order::Run, 50), "not in manual mode yet");
	zassert_true(port.Give(Order::StartManual, 0));
	zassert_true(port.Give(Order::Run, -50));
	k_msleep(200);
	zassert_equal(protocol->GetSpeed(), -2500);
	zassert_true(protocol->IsEnabled());
	zassert_true(shown.myIsManual);
	zassert_true(port.Give(Order::Run, 0));
	k_msleep(500);
	zassert_false(protocol->IsEnabled());

	zassert_true(port.Give(Order::Run, 50));
	k_msleep(200);
	zassert_true(port.Give(Order::StopManual, 0));
	k_msleep(500);
	zassert_false(protocol->IsEnabled());
	zassert_false(shown.myIsManual);
}

ZTEST(station, test_e_stop_ends_manual_mode)
{
	zassert_true(port.Give(Order::StartManual, 0));
	zassert_true(port.Give(Order::Run, 50));
	k_msleep(200);
	pins.myIsEStopOpen = true;
	k_msleep(50);
	zassert_false(protocol->IsEnabled());
	zassert_false(shown.myIsManual);
	zassert_false(port.Give(Order::StartManual, 0));
}

ZTEST(station, test_silent_console_is_a_fault)
{
	zassert_true(port.Give(Order::StartManual, 0));
	zassert_true(port.Give(Order::Run, 50));
	for (int i{0}; i < 5; ++i)
	{
		k_msleep(20000);
		zassert_true(protocol->IsEnabled());
		port.NoteConsole();
	}
	k_msleep(31000);
	zassert_false(protocol->IsEnabled());
	zassert_true(IsState(State::ConsoleLost));
	zassert_equal(shown.myAdvice, Advice::PressClear);
}

ZTEST(station, test_raw_mode)
{
	zassert_true(port.Give(Order::StartRaw, 0));
	k_msleep(100);
	protocol->myMessageCount = 0U;
	k_msleep(500);
	zassert_equal(protocol->myMessageCount, 0U, "the program sends nothing");
	std::uint32_t timeUs{0U};
	Message speed{MakeWrite(137U, 200U)};
	zassert_equal(port.Ask(speed, timeUs), Answer::Reply);
	Message enable{MakeWrite(98U, 1U)};
	zassert_equal(port.Ask(enable, timeUs), Answer::Reply);
	zassert_true(protocol->IsEnabled());
	zassert_true(IsState(State::Raw));

	pins.myIsEStopOpen = true;
	k_msleep(50);
	zassert_false(protocol->IsEnabled());
	zassert_equal(port.Ask(enable, timeUs), Answer::NeedsRaw);
}

ZTEST(station, test_gear_buttons)
{
	pins.myIsNextGearClosed = true;
	k_msleep(60);
	zassert_equal(port.GetSnapshot().myGears.mySelected, 1);
	zassert_ok(std::strcmp(shown.myNotice.data(), "Gear High"), "%s", shown.myNotice.data());
	pins.myIsNextGearClosed = false;
	k_msleep(2100);
	zassert_equal(shown.myNotice[0], '\0');
	pins.myIsPreviousGearClosed = true;
	k_msleep(60);
	zassert_ok(std::strcmp(shown.myNotice.data(), "Gear Low"), "%s", shown.myNotice.data());
}

ZTEST(station, test_long_gear_name)
{
	zassert_true(port.SetGears(Spindle::ParseGears("1,1,0\nMid high,1,2\n").value_or(Gears{})));
	k_msleep(50);
	zassert_ok(std::strcmp(shown.myNotice.data(), "Mid high"), "%s", shown.myNotice.data());
}

ZTEST(station, test_new_gears_while_running)
{
	SetSwitchForward(true);
	Gears gears{Spindle::ParseGears("1,1,0\nBack,1,8\n").value_or(Gears{})};
	zassert_true(port.SetGears(gears));
	k_msleep(50);
	zassert_true(IsState(State::Running));
	zassert_equal(port.GetSnapshot().myGears.myCount, 1);
	zassert_ok(std::strcmp(shown.myNotice.data(), "Gear Back"), "%s", shown.myNotice.data());

	gears.mySelected = 5U;
	zassert_false(port.SetGears(gears));
	k_msleep(50);
	zassert_equal(port.GetSnapshot().myGears.mySelected, 0);
}

ZTEST(station, test_snapshot)
{
	pins.myEncoderCount = 7;
	k_msleep(50);
	const Snapshot snapshot{port.GetSnapshot()};
	zassert_equal(snapshot.myPins.myEncoderCount, 7);
	zassert_equal(snapshot.myView.myState, State::Stopped);
	zassert_false(snapshot.myIsRestartNeeded);
}

// New parameters

ZTEST(saving, test_saves_parameters)
{
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_true(port.Save(MakeChanges({{60U, 250, 100}})));
	zassert_true(store.myChanges.myIsPending, "kept before the drive gets them");
	k_msleep(50);
	zassert_true(IsState(State::Synchronizing));
	zassert_equal(port.GetChanges().myCount, 1U);
	zassert_true(port.GetChanges().myIsPending);
	k_msleep(6000);
	zassert_equal(protocol->myStored[60], 250);
	zassert_true(IsState(State::Stopped));
	zassert_false(store.myChanges.myIsPending);
	zassert_false(port.GetChanges().myIsPending);

	// Once more: the first one's success doesn't count for the second.
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_true(port.Save(MakeChanges({{60U, 300, 250}})));
	k_msleep(6000);
	zassert_equal(protocol->myStored[60], 300);
	zassert_equal(store.mySaveCount, 4U, "no needless writes to the flash");
}

ZTEST(saving, test_only_in_setup)
{
	zassert_false(port.Save(MakeChanges({{60U, 250, 100}})));
	k_msleep(200);
	zassert_equal(protocol->myParameters[60], 100);
	zassert_equal(store.mySaveCount, 0U);
	SetSwitchForward(true);
	zassert_false(port.Save(MakeChanges({{60U, 250, 100}})));
	zassert_true(IsState(State::Running));
}

ZTEST(saving, test_nothing_changes_if_the_panel_cannot_keep_it)
{
	store.myIsBroken = true;
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_false(port.Save(MakeChanges({{60U, 250, 100}})));
	k_msleep(200);
	zassert_equal(protocol->myParameters[60], 100);
	zassert_true(IsState(State::Setup));
}

ZTEST(saving, test_continues_after_a_power_failure)
{
	for (const std::int32_t timeMs : {5, 20, 40, 100, 1000, 5200})
	{
		protocol->myParameters[60] = 100;
		protocol->myParameters[61] = 0;
		protocol->myStored = protocol->myParameters;
		zassert_true(port.Give(Order::StartSetup, 0));
		zassert_true(port.Save(MakeChanges({{60U, 250, 100}, {61U, 7, 0}})));
		k_msleep(timeMs);
		Stop();
		protocol->Restart(); // the drive too
		pins.myIsForwardClosed = true;
		Start();
		k_msleep(12000);
		zassert_equal(protocol->myStored[60], 250, "after %d ms", timeMs);
		zassert_equal(protocol->myStored[61], 7, "after %d ms", timeMs);
		zassert_false(store.myChanges.myIsPending);
		zassert_true(IsState(State::Interlocked), "the motor didn't start");
		pins.myIsForwardClosed = false;
		k_msleep(100);
	}
}

ZTEST(saving, test_failure_can_be_tried_again)
{
	protocol->myRefusedParameter = 61U;
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_true(port.Save(MakeChanges({{60U, 250, 100}, {61U, 7, 0}})));
	k_msleep(1000);
	zassert_true(IsState(State::SyncFailed));
	zassert_equal(shown.myDetail, 61U);
	zassert_true(store.myChanges.myIsPending);
	zassert_false(port.Give(Order::StartSetup, 0));

	Changes changes{port.GetChanges()};
	protocol->myRefusedParameter = 0U;
	zassert_true(port.Save(changes));
	k_msleep(6000);
	zassert_equal(protocol->myStored[61], 7);
	zassert_true(IsState(State::Stopped));
}

ZTEST(saving, test_failure_can_be_given_up)
{
	zassert_false(port.Give(Order::ForgetChanges, 0), "nothing to forget");
	protocol->myIsRefusingStore = true;
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_true(port.Save(MakeChanges({{60U, 250, 100}})));
	k_msleep(1000);
	zassert_true(IsState(State::SyncFailed));
	zassert_true(port.Give(Order::ForgetChanges, 0));
	k_msleep(50);
	zassert_true(IsState(State::Stopped));
	zassert_false(store.myChanges.myIsPending);
	Stop();
	Start();
	zassert_true(IsState(State::Stopped));
}

ZTEST(saving, test_motor_stays_off_until_the_drive_has_restarted)
{
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_true(port.Save(MakeChanges({{38U, 7, 0}})));
	k_msleep(6000);
	zassert_true(IsState(State::RestartNeeded));
	zassert_true(port.GetSnapshot().myIsRestartNeeded);
	zassert_true(store.myChanges.myIsRestartNeeded);
	zassert_false(store.myChanges.myIsPending);

	// The panel remembers it, and also while something else is saved.
	Stop();
	Start();
	k_msleep(500);
	zassert_true(IsState(State::RestartNeeded));
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_true(port.Save(MakeChanges({{60U, 250, 100}})));
	k_msleep(20);
	Stop();
	Start();
	k_msleep(12000);
	zassert_equal(protocol->myStored[60], 250);
	zassert_true(IsState(State::RestartNeeded));

	protocol->Restart();
	k_msleep(500);
	zassert_true(IsState(State::Stopped));
	zassert_false(store.myChanges.myIsRestartNeeded);
	zassert_false(port.GetSnapshot().myIsRestartNeeded);
	zassert_equal(protocol->myStored[marker], 50);
}

ZTEST(saving, test_someone_can_say_that_the_drive_has_restarted)
{
	zassert_false(port.Give(Order::ConfirmRestart, 0), "it doesn't need to");
	zassert_true(port.Give(Order::StartSetup, 0));
	zassert_true(port.Save(MakeChanges({{38U, 7, 0}})));
	k_msleep(6000);
	zassert_true(port.Give(Order::ConfirmRestart, 0));
	k_msleep(500);
	zassert_true(IsState(State::Stopped));
	zassert_false(store.myChanges.myIsRestartNeeded);
	zassert_equal(protocol->myParameters[marker], 50);
}

// The firmware's own thread. It never ends, so this has a drive for itself.
ZTEST_SUITE(drivetask, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(drivetask, test_starts_and_disables_the_drive)
{
	static FakeProtocol other{};
	static Spindle::MessageBox messages{};
	static DriveTask task{other, messages};
	other.myParameters[98] = 1;
	task.Start();
	k_msleep(20);
	zassert_false(other.IsEnabled());
	k_msleep(200);
	zassert_true(task.GetStatus().myIsConnected);
	zassert_true(task.GetStatus().myIsDisabled);
}
