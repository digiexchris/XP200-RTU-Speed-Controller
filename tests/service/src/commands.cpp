// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "fakebackend.hpp"

#include <initializer_list>

using Spindle::Answer;
using Spindle::Message;
using Spindle::Order;
using Spindle::Origin;
using Spindle::State;

namespace
{
	struct Bench
	{
		bool Run(const char *aLine, Origin anOrigin = Origin::Console)
		{
			myText.myText.clear();
			return Spindle::RunCommand(aLine, anOrigin, myBackend, myText);
		}

		FakeBackend myBackend{};
		Text myText{};
	};

	void AssertSent(const Message &aMessage, std::uint8_t aCode, std::initializer_list<std::uint8_t> someData)
	{
		zassert_equal(aMessage.myCode, aCode);
		zassert_equal(aMessage.myLength, someData.size());
		zassert_mem_equal(aMessage.myData.data(), someData.begin(), someData.size());
	}
}

ZTEST_SUITE(commands, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(commands, test_unknown_command_and_help)
{
	Bench bench{};
	zassert_false(bench.Run("launch"));
	zassert_true(bench.myText.Has("help"));
	zassert_false(bench.Run(""));
	zassert_true(bench.Run("help"));
	zassert_true(bench.myText.Has("write"));
	zassert_true(bench.Run("help", Origin::Page));
	zassert_true(bench.myText.Has("setup"));
	zassert_false(bench.myText.Has("write"));
	zassert_true(bench.Run("help", Origin::NewPage));
	zassert_false(bench.myText.Has("setup"));
}

ZTEST(commands, test_status)
{
	Bench bench{};
	bench.myBackend.myStatus = {{0x00, -1200}, {0x09, 35}, {0x0B, 12}, {0x0E, -1250}, {0x1A, 13}};
	bench.myBackend.mySnapshot.myLongestPassMs = 42U;
	zassert_true(bench.Run("status", Origin::Page));
	zassert_true(bench.myText.Has("Speed: -1200 rpm\n"), "%s", bench.myText.myText.c_str());
	zassert_true(bench.myText.Has("Set speed: -1250 rpm\n"));
	zassert_true(bench.myText.Has("Torque: 35 %\n"));
	zassert_true(bench.myText.Has("Current: 1.2 A\n"));
	zassert_true(bench.myText.Has("Alarm code: 13\n"));
	zassert_true(bench.myText.Has("Panel: STOPPED\n"));
	zassert_true(bench.myText.Has("Longest control pass: 42 ms\n"));

	// Also while the display shows the address.
	bench.myBackend.mySnapshot.myView.myNetwork.emplace();
	zassert_true(bench.Run("status"));
	zassert_true(bench.myText.Has("Panel: STOPPED\n"));
}

ZTEST(commands, test_status_shows_the_network_and_the_contacts)
{
	Bench bench{};
	bench.myBackend.mySnapshot.myPins.myIsEStopOpen = false;
	bench.myBackend.mySnapshot.myPins.myIsReverseClosed = true;
	Spindle::NetworkStatus &network{bench.myBackend.mySnapshot.myNetwork};
	zassert_true(bench.Run("status", Origin::NewPage));
	zassert_true(bench.myText.Has("Network: no Wi-Fi\n"), "%s", bench.myText.myText.c_str());
	zassert_false(bench.myText.Has("Address"));
	zassert_true(bench.myText.Has("E-stop: closed (released)\n"));
	zassert_true(bench.myText.Has("Switch at Rev: closed\n"));
	zassert_true(bench.myText.Has("Jog forward: open\n"));

	network.myMode = Spindle::NetworkMode::Starting;
	zassert_true(bench.Run("status"));
	zassert_true(bench.myText.Has("Network: starting\n"));

	network.myName = {'S', 'h', 'o', 'p'};
	network.myMode = Spindle::NetworkMode::Joining;
	zassert_true(bench.Run("status"));
	zassert_true(bench.myText.Has("Network: joining Shop\n"));

	network.myMode = Spindle::NetworkMode::Joined;
	zassert_true(bench.Run("status"));
	zassert_true(bench.myText.Has("Network: joined Shop\nAddress: none yet\n"));
	network.myAddress = {10U, 0U, 0U, 12U};
	zassert_true(bench.Run("status"));
	zassert_true(bench.myText.Has("Address: http://10.0.0.12\n"));

	network.myMode = Spindle::NetworkMode::AccessPoint;
	zassert_true(bench.Run("status"));
	zassert_true(bench.myText.Has("Network: its own, Shop\n"));
}

ZTEST(commands, test_status_without_the_drive)
{
	Bench bench{};
	bench.myBackend.myAnswer = Answer::NoReply;
	zassert_false(bench.Run("status"));
	zassert_true(bench.myText.Has("Network: no Wi-Fi\n"), "the rest is still there");
	zassert_true(bench.myText.Has("E-stop: "));
	zassert_true(bench.myText.Has("Longest control pass"));
}

ZTEST(commands, test_inputs)
{
	Bench bench{};
	bench.myBackend.mySnapshot.myPins.myIsEStopOpen = true;
	bench.myBackend.mySnapshot.myPins.myIsForwardClosed = true;
	bench.myBackend.mySnapshot.myPins.myEncoderCount = -14;
	zassert_true(bench.Run("inputs", Origin::Page));
	zassert_true(bench.myText.Has("E-stop: open (pressed)\n"), "%s", bench.myText.myText.c_str());
	zassert_true(bench.myText.Has("Switch at Fwd: closed\n"));
	zassert_true(bench.myText.Has("Switch at Rev: open\n"));
	zassert_true(bench.myText.Has("Encoder: -14\n"));
	zassert_true(bench.myText.Has("Next gear: open\n"));
	zassert_true(bench.myText.Has("Previous gear: open\n"));
	zassert_equal(bench.myBackend.myAskCount, 0);
}

ZTEST(commands, test_link)
{
	Bench bench{};
	zassert_true(bench.Run("link", Origin::Page));
	zassert_equal(bench.myBackend.myAskCount, 20);
	zassert_true(bench.myText.Has("20 of 20 answered\n"), "%s", bench.myText.myText.c_str());
	zassert_true(bench.myText.Has("Fastest 12.3 ms, average 12.3 ms, slowest 12.3 ms\n"));

	bench.myBackend.myAnswer = Answer::NoReply;
	zassert_false(bench.Run("link", Origin::Page));
	zassert_true(bench.myText.Has("0 of 20 answered\n"));
}

ZTEST(commands, test_params)
{
	Bench bench{};
	bench.myBackend.myHidden = {10};
	zassert_true(bench.Run("params", Origin::Page));
	// 26 blocks of 8. The one with a hidden parameter is read again, one by one.
	zassert_equal(bench.myBackend.myAskCount, 26 + 8);
	zassert_true(bench.myText.Has("Pr004 1\n"), "%s", bench.myText.myText.c_str());
	zassert_true(bench.myText.Has("Pr100 -15\n"));
	zassert_true(bench.myText.Has("Pr009 0\n"));
	zassert_false(bench.myText.Has("Pr010 "));
	zassert_true(bench.myText.Has("Pr207 0\n"));
	zassert_true(bench.myText.Has("207 of 208 could be read\n"));
}

ZTEST(commands, test_params_gives_up_without_a_drive)
{
	Bench bench{};
	bench.myBackend.myAnswer = Answer::NoReply;
	zassert_false(bench.Run("params"));
	zassert_equal(bench.myBackend.myAskCount, 3);
	zassert_true(bench.myText.Has("The drive doesn't answer\n"), "%s", bench.myText.myText.c_str());
}

ZTEST(commands, test_long_commands_wait_until_the_motor_is_stopped)
{
	Bench bench{};
	for (const State state : {State::Running, State::Jogging, State::Stopping, State::Holding})
	{
		bench.myBackend.mySnapshot.myView.myState = state;
		for (const char *command : {"params", "check", "link"})
		{
			zassert_false(bench.Run(command), "%s", command);
			zassert_true(bench.myText.Has("Stop the motor first\n"));
		}
	}
	zassert_equal(bench.myBackend.myAskCount, 0);
	zassert_true(bench.Run("status"));
}

ZTEST(commands, test_setup)
{
	Bench bench{};
	zassert_true(bench.Run("setup on", Origin::Page));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::StartSetup);
	zassert_true(bench.Run("setup off", Origin::Page));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::StopSetup);

	bench.myBackend.myIsPossible = false;
	zassert_false(bench.Run("setup on", Origin::Page));
	zassert_true(bench.myText.Has("Turn the switch to Off"), "%s", bench.myText.myText.c_str());
}

ZTEST(commands, test_set)
{
	Bench bench{};
	zassert_true(bench.Run("set 75 3000", Origin::Page), "%s", bench.myText.myText.c_str());
	zassert_equal(bench.myBackend.myChanges.myCount, 1U);
	zassert_equal(bench.myBackend.myChanges.myChanges[0].myParameter, 75U);
	zassert_equal(bench.myBackend.myChanges.myChanges[0].myConfig, 3000);
	zassert_false(bench.Run("set 100 1", Origin::Page), "the e-stop's input");
	zassert_equal(bench.myBackend.mySaveCount, 1);
}

ZTEST(commands, test_unfinished_changes)
{
	Bench bench{};
	for (const char *const line : {"retry", "undo", "keep"})
	{
		zassert_false(bench.Run(line, Origin::Page), "%s", line);
		bench.myBackend.myChanges.myChanges[0] = {75U, 3000, 4000};
		bench.myBackend.myChanges.myCount = 1U;
		bench.myBackend.myChanges.myIsPending = true;
		bench.myBackend.mySnapshot.myView.myState = State::SyncFailed;
		bench.myBackend.mySnapshot.myView.myDetail = 75U;
		zassert_true(bench.Run("changes", Origin::NewPage));
		zassert_true(bench.myText.Has("Pr075 3000 5000\n"), "%s", bench.myText.myText.c_str());
		zassert_true(bench.Run(line, Origin::Page), "%s", line);
		const int config{bench.myBackend.myChanges.myChanges[0].myConfig};
		zassert_equal(config, (line[0] == 'r') ? 3000 : ((line[0] == 'u') ? 4000 : 5000), "%s", line);
		bench.myBackend.mySnapshot.myView.myState = State::Stopped;
	}
}

ZTEST(commands, test_restarted)
{
	Bench bench{};
	zassert_true(bench.Run("restarted", Origin::Page));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::ConfirmRestart);
	bench.myBackend.myIsPossible = false;
	zassert_false(bench.Run("restarted", Origin::Page));
	zassert_false(bench.myText.myText.empty());
}

ZTEST(commands, test_check)
{
	Bench bench{};
	zassert_true(bench.Run("check", Origin::Page));
	zassert_true(bench.myText.Has("All settings are right\n"), "%s", bench.myText.myText.c_str());

	bench.myBackend.myParameters[100] = 1;
	bench.myBackend.myParameters[61] = 2000;
	bench.myBackend.myHidden = {136};
	zassert_false(bench.Run("check"));
	zassert_true(bench.myText.Has("Pr100 is 1, should be -15\n"), "%s", bench.myText.myText.c_str());
	zassert_true(bench.myText.Has("Pr061 is 2000, should be 1200 or less\n"));
	zassert_true(bench.myText.Has("Pr136 can't be read, should be 0\n"));
	zassert_false(bench.myText.Has("Pr004"));
}

ZTEST(commands, test_read_and_state)
{
	Bench bench{};
	zassert_true(bench.Run("read 100"));
	AssertSent(bench.myBackend.myLast, 0x03, {0, 100, 0, 1});
	zassert_true(bench.myText.Has("100: -15 (0xFFF1)\n"), "%s", bench.myText.myText.c_str());
	zassert_true(bench.Run("  read  0x64   2 ", Origin::Page));
	AssertSent(bench.myBackend.myLast, 0x03, {0, 100, 0, 2});
	bench.myBackend.myStatus[0x1A] = 13;
	zassert_true(bench.Run("state 0x1A"));
	AssertSent(bench.myBackend.myLast, 0x04, {0, 0x1A, 0, 1});
	zassert_true(bench.myText.Has("26: 13 (0x000D)\n"));
}

ZTEST(commands, test_refusals_are_explained)
{
	Bench bench{};
	bench.myBackend.myHidden = {10};
	zassert_false(bench.Run("read 10"));
	zassert_true(bench.myText.Has("The drive refused: error 2\n"), "%s", bench.myText.myText.c_str());
	bench.myBackend.myAnswer = Answer::NoReply;
	zassert_false(bench.Run("read 10"));
	zassert_true(bench.myText.Has("The drive doesn't answer\n"));
}

ZTEST(commands, test_bad_arguments)
{
	Bench bench{};
	for (const char *line : {"read", "read x", "read 1 9", "read 1 0", "read 70000", "read -1", "read 1 2 3", "write 1", "write 1 70000",
							 "write 1 2 3", "manual", "manual maybe", "run", "run 101", "run -101", "run x", "set 75", "set 75 40000", "set -1 0", "set 70000 1", "stop 1", "raw", "raw 3 256", "raw zz", "raw 3 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0"})
	{
		zassert_false(bench.Run(line), "%s", line);
		zassert_false(bench.myText.myText.empty(), "%s", line);
	}
	zassert_equal(bench.myBackend.myAskCount, 0);
	zassert_true(bench.myBackend.myOrders.empty());
}

ZTEST(commands, test_manual_mode)
{
	Bench bench{};
	zassert_true(bench.Run("manual on"));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::StartManual);
	zassert_true(bench.myText.Has("e-stop"), "%s", bench.myText.myText.c_str());
	zassert_true(bench.Run("run -40"));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::Run);
	zassert_equal(bench.myBackend.myOrders.back().second, -40);
	zassert_true(bench.Run("stop"));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::Run);
	zassert_equal(bench.myBackend.myOrders.back().second, 0);
	zassert_true(bench.Run("manual off"));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::StopManual);

	bench.myBackend.myIsPossible = false;
	zassert_false(bench.Run("manual on"));
	zassert_false(bench.myText.myText.empty());
	zassert_false(bench.Run("run 40"));
	zassert_true(bench.myText.Has("manual on"), "%s", bench.myText.myText.c_str());
	zassert_false(bench.Run("stop"));
}

ZTEST(commands, test_raw_mode_and_write)
{
	Bench bench{};
	bench.myBackend.myAnswer = Answer::NeedsRaw;
	zassert_false(bench.Run("write 137 100"));
	zassert_true(bench.myText.Has("manual raw"), "%s", bench.myText.myText.c_str());
	bench.myBackend.myAnswer = Answer::Forbidden;
	zassert_false(bench.Run("write 100 1"));
	zassert_true(bench.myText.Has("Not allowed"));

	bench.myBackend.myAnswer = Answer::Reply;
	zassert_true(bench.Run("manual raw"));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::StartRaw);
	zassert_true(bench.Run("write 137 -100"));
	AssertSent(bench.myBackend.myLast, 0x06, {0, 137, 0xFF, 0x9C});
	zassert_true(bench.Run("clear"));
	AssertSent(bench.myBackend.myLast, 0x43, {});
}

ZTEST(commands, test_raw)
{
	Bench bench{};
	bench.myBackend.myParameters[4] = 0x1234;
	zassert_true(bench.Run("raw 03 00 04 00 01"));
	AssertSent(bench.myBackend.myLast, 0x03, {0, 4, 0, 1});
	zassert_true(bench.myText.Has("Reply: 03 02 12 34 (12.3 ms)\n"), "%s", bench.myText.myText.c_str());
}

ZTEST(commands, test_who_may_do_what)
{
	// The page never moves the motor.
	Bench bench{};
	for (const char *line : {"manual on", "manual raw", "run 10", "stop", "raw 03 00 04 00 01", "write 75 100", "clear"})
	{
		for (const Origin origin : {Origin::Page, Origin::NewPage})
		{
			zassert_false(bench.Run(line, origin), "%s", line);
			zassert_true(bench.myText.Has("USB console"), "%s", line);
		}
	}
	for (const char *line : {"setup on", "set 75 100", "retry", "undo", "keep", "restarted"})
	{
		zassert_false(bench.Run(line, Origin::NewPage), "%s", line);
		zassert_true(bench.myText.Has("password"), "%s", line);
	}
	zassert_equal(bench.myBackend.myAskCount, 0);
	zassert_true(bench.myBackend.myOrders.empty());
	zassert_true(bench.Run("params", Origin::NewPage));
}
