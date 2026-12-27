// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "display/screen.hpp"

using Spindle::Advice;
using Spindle::Config;
using Spindle::DriveStatus;
using Spindle::Inputs;
using Spindle::Machine;
using Spindle::Screen;
using Spindle::State;
using Spindle::View;

namespace
{
	View MakeConnected(State aState)
	{
		View view{};
		view.myState = aState;
		view.mySpeed = 1200;
		view.mySelectedSpeed = 1250;
		view.myJogPercent = 10;
		view.myIsConnected = true;
		return view;
	}

	void Expect(const View &aView, const char *aTitle, const char *aValue, const char *aFooter)
	{
		const Screen screen{Spindle::Compose(aView)};
		zassert_str_equal(screen.myTitle.data(), aTitle);
		zassert_str_equal(screen.myValue.data(), aValue);
		zassert_str_equal(screen.myFooter.data(), aFooter);
	}
}

ZTEST(screen, test_stopped)
{
	View view{MakeConnected(State::Stopped)};
	view.mySpeed = 0;
	Expect(view, "STOPPED", "0 rpm", "Set 1250 rpm");
}

// The console runs the motor through the same state machine, so the state matters too.
ZTEST(screen, test_manual_mode)
{
	View view{MakeConnected(State::Running)};
	view.myIsManual = true;
	Expect(view, "FWD", "1200 rpm", "By console");
	view.myState = State::Raw;
	Expect(view, "RAW", "", "By console");
}

ZTEST(screen, test_locked_states)
{
	View view{MakeConnected(State::Setup)};
	Expect(view, "SETUP", "", "Motor is off");
	view.myState = State::Synchronizing;
	Expect(view, "SAVING", "", "Please wait");
	view.myState = State::RestartNeeded;
	Expect(view, "RESTART", "DRIVE", "Off and on");
	view.myState = State::SyncFailed;
	view.myDetail = 75U;
	Expect(view, "FAILED", "Pr75", "See settings");
	view.myDetail = 0U;
	Expect(view, "FAILED", "", "See settings");
}

ZTEST(screen, test_notice)
{
	View view{MakeConnected(State::Stopped)};
	view.myNotice = {'G', 'e', 'a', 'r', ' ', 'L', 'o', 'w'};
	Expect(view, "STOPPED", "1200 rpm", "Gear Low");
	View other{view};
	zassert_true(view == other);
	other.myNotice[5] = 'H';
	zassert_false(view == other);
}

// While someone holds the buttons for it.
ZTEST(screen, test_network)
{
	View view{MakeConnected(State::Running)};
	view.myIsManual = true;
	view.myNotice = {'G', 'e', 'a', 'r'};
	Spindle::NetworkStatus network{};
	view.myNetwork = network;
	Expect(view, "NO WI-FI", "", "");

	network.myName = {'X', 'P', '2', '0', '0', '-', 'p', 'a', 'n', 'e', 'l'};
	network.myMode = Spindle::NetworkMode::AccessPoint;
	network.myAddress = {192U, 168U, 4U, 1U};
	view.myNetwork = network;
	Expect(view, "192.168.", "4.1", "XP200-panel");

	network.myMode = Spindle::NetworkMode::Joined;
	network.myName = {'A', ' ', 'n', 'a', 'm', 'e', ' ', 't', 'o', 'o', ' ', 'l', 'o', 'n', 'g'};
	network.myAddress = {255U, 255U, 255U, 255U};
	view.myNetwork = network;
	Expect(view, "255.255.", "255.255", "A name too l");

	network.myAddress = {};
	view.myNetwork = network;
	Expect(view, "WI-FI", "", "No address");
	network.myMode = Spindle::NetworkMode::Joining;
	view.myNetwork = network;
	Expect(view, "WI-FI", "", "Joining");
	network.myMode = Spindle::NetworkMode::Starting;
	view.myNetwork = network;
	Expect(view, "WI-FI", "", "Starting");
}

ZTEST(screen, test_running)
{
	View view{MakeConnected(State::Running)};
	Expect(view, "FWD", "1200 rpm", "Set 1250 rpm");
	view.myIsReversed = true;
	view.mySpeed = -1200;
	Expect(view, "REV", "1200 rpm", "Set 1250 rpm");
}

ZTEST(screen, test_jogging)
{
	View view{MakeConnected(State::Jogging)};
	Expect(view, "JOG FWD", "1200 rpm", "Jog 10%");
	view.myIsReversed = true;
	view.myJogPercent = 100;
	Expect(view, "JOG REV", "1200 rpm", "Jog 100%");
}

ZTEST(screen, test_stopping_and_holding)
{
	Expect(MakeConnected(State::Stopping), "STOPPING", "1200 rpm", "Set 1250 rpm");
	Expect(MakeConnected(State::Holding), "HOLDING", "1200 rpm", "Set 1250 rpm");
}

ZTEST(screen, test_interlocked_says_what_to_do)
{
	View view{MakeConnected(State::Interlocked)};
	view.myAdvice = Advice::TurnOff;
	Expect(view, "LOCKED", "1200 rpm", "Turn to Off");
}

ZTEST(screen, test_faults_say_what_to_do)
{
	struct Case
	{
		State myState;
		const char *myTitle;
		const char *myValue;
	};
	for (const Case &item : {Case{State::Alarm, "ALARM", "12"}, Case{State::Mismatch, "MISMATCH", "1200 rpm"}, Case{State::Refused, "REFUSED", "1200 rpm"},
							 Case{State::ConsoleLost, "CONSOLE", "1200 rpm"}, Case{State::EStopped, "E-STOP", "1200 rpm"}})
	{
		View view{MakeConnected(item.myState)};
		view.myDetail = (item.myState == State::Alarm) ? 12U : 0U;
		view.myAdvice = Advice::TurnOff;
		Expect(view, item.myTitle, item.myValue, "Turn to Off");
		view.myAdvice = Advice::Wait;
		Expect(view, item.myTitle, item.myValue, "Please wait");
		view.myAdvice = Advice::PressClear;
		Expect(view, item.myTitle, item.myValue, "Press clear");
	}
	View view{MakeConnected(State::EStopped)};
	view.myAdvice = Advice::ReleaseEStop;
	Expect(view, "E-STOP", "1200 rpm", "Release it");
}

ZTEST(screen, test_longest_alarm_code)
{
	View view{MakeConnected(State::Alarm)};
	view.myDetail = 65535;
	Expect(view, "ALARM", "65535", "");
}

// An old speed would be misleading.
ZTEST(screen, test_no_speed_without_the_drive)
{
	View view{MakeConnected(State::Disconnected)};
	view.myIsConnected = false;
	view.myAdvice = Advice::CheckCable;
	Expect(view, "NO DRIVE", "", "Check cable");
	view.myState = State::EStopped;
	view.myAdvice = Advice::ReleaseEStop;
	Expect(view, "E-STOP", "", "No drive");
}

ZTEST(screen, test_longest_numbers_fit)
{
	View view{MakeConnected(State::Running)};
	view.mySpeed = 5000;
	view.mySelectedSpeed = 5000;
	Expect(view, "FWD", "5000 rpm", "Set 5000 rpm");
}

ZTEST(screen, test_too_long_is_cut_off)
{
	View view{MakeConnected(State::Running)};
	view.mySpeed = -32768;
	view.mySelectedSpeed = -32768;
	Expect(view, "FWD", "32768 rp", "Set -32768 r");
}

ZTEST(view, test_copies_the_machine_and_the_status)
{
	Machine machine{Config{}};
	Inputs inputs{};
	inputs.myIsEStopPressed = false;
	DriveStatus status{};
	status.mySpeed = -7;
	status.myMaxSpeed = 5000;
	status.myIsConnected = true;
	static_cast<void>(machine.Decide(inputs, status, 10));
	static_cast<void>(machine.Decide(inputs, status, 10));
	inputs.mySelector = Spindle::SelectorPosition::Reverse;
	inputs.myEncoderSteps = 4;
	static_cast<void>(machine.Decide(inputs, status, 10));

	View view{Spindle::MakeView(machine, status)};
	zassert_equal(view.myState, State::Running);
	zassert_equal(view.mySpeed, -7);
	zassert_equal(view.mySelectedSpeed, 200);
	zassert_equal(view.mySpeedPercent, 4);
	zassert_equal(view.myJogPercent, 10);
	zassert_equal(view.myAdvice, Advice::None);
	zassert_true(view.myIsReversed);
	zassert_true(view.myIsConnected);
	zassert_false(view.myIsManual);

	status.myAlarmCode = 5U;
	static_cast<void>(machine.Decide(inputs, status, 10));
	view = Spindle::MakeView(machine, status);
	zassert_equal(view.myState, State::Alarm);
	zassert_equal(view.myDetail, 5U);
	zassert_equal(view.myAdvice, Advice::TurnOff);

	Machine other{Config{}};
	inputs.mySelector = Spindle::SelectorPosition::Off;
	status.myAlarmCode = 0U;
	static_cast<void>(other.Decide(inputs, status, 10));
	zassert_true(other.StartManual(false));
	zassert_true(Spindle::MakeView(other, status).myIsManual);
}

ZTEST(view, test_equal_only_if_the_network_is)
{
	const View view{MakeConnected(State::Running)};
	View other{view};
	other.myNetwork.emplace();
	zassert_false(view == other);
	View same{other};
	zassert_true(same == other);
	same.myNetwork->myAddress[0] = 10U;
	zassert_false(same == other);
}

ZTEST(view, test_equal_only_if_everything_is)
{
	const View view{MakeConnected(State::Running)};
	zassert_true(view == view);

	View other{view};
	other.mySpeed = 1;
	zassert_false(view == other);
	other = view;
	other.mySelectedSpeed = 1;
	zassert_false(view == other);
	other = view;
	other.mySpeedPercent = 1;
	zassert_false(view == other);
	other = view;
	other.myJogPercent = 1;
	zassert_false(view == other);
	other = view;
	other.myDetail = 1;
	zassert_false(view == other);
	other = view;
	other.myState = State::Stopped;
	zassert_false(view == other);
	other = view;
	other.myIsConnected = false;
	zassert_false(view == other);
	other = view;
	other.myIsReversed = true;
	zassert_false(view == other);
	other = view;
	other.myIsManual = true;
	zassert_false(view == other);
	other = view;
	other.myAdvice = Advice::Wait;
	zassert_false(view == other);
}

ZTEST_SUITE(screen, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(view, nullptr, nullptr, nullptr, nullptr, nullptr);
