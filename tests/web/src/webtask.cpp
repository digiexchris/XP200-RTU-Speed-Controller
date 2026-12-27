// SPDX-License-Identifier: MIT

// The whole web interface with the real control loop, but a drive that always agrees.

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include "../../common/fakeprotocol.hpp"
#include "service/changestore.hpp"
#include "service/drivetask.hpp"
#include "service/station.hpp"
#include "web/preferencestore.hpp"
#include "web/webtask.hpp"

#include <atomic>
#include <string>

using Spindle::Gears;
using Spindle::Pins;
using Spindle::Port;
using Spindle::Preferences;
using Spindle::State;
using Spindle::WebTask;

namespace
{
	std::atomic<bool> isRestarted{false};
	std::atomic<int> usedCount{0};
	FakeProtocol protocol{};
	Port port{};
	Spindle::DriveTask drive{protocol, port.GetMessages()};
	Spindle::NoChangeStore changes{};
	WebTask task{port};
	Pins pins{};
	K_SEM_DEFINE(networkStart, 0, 1);

	K_THREAD_STACK_DEFINE(controlStack, 8192);
	k_thread controlThread;

	void Control(void *, void *, void *)
	{
		static Spindle::Station station{drive, port, changes, Gears{}, 1U};
		std::int64_t last{k_uptime_get()};
		while (true)
		{
			static_cast<void>(station.Step(pins, static_cast<std::uint32_t>(k_uptime_delta(&last))));
			k_msleep(10);
		}
	}

	Gears MakeGears(const char *aText) { return Spindle::ParseGears(aText).value_or(Gears{}); }
	Gears GetStoredGears() { return Spindle::LoadPreferences().myGears; }

	void *Setup()
	{
		Preferences preferences{};
		preferences.myGears = MakeGears("3,5,1\nLow,1,4\nHigh,1,1\n");
		zassert_true(Spindle::StorePreferences(preferences));

		// The web task may start before the control loop, and must not lose the gears.
		task.Start();
		k_msleep(3000);
		zassert_equal(GetStoredGears().myCount, 2U);
		pins.myIsEStopOpen = false;
		drive.Start();
		k_thread_create(&controlThread, controlStack, K_THREAD_STACK_SIZEOF(controlStack), Control, nullptr, nullptr, nullptr, 0, 0, K_NO_WAIT);
		k_msleep(4000);
		return nullptr;
	}
}

// In place of Zephyr's, which would end the tests.
extern "C" void __wrap_sys_reboot(int)
{
	isRestarted = true;
	k_sleep(K_FOREVER);
}

// In place of Network::Start: Wi-Fi that takes as long as the test wants.
extern "C" void __wrap__ZN7Spindle7Network5StartERKNS_11PreferencesE(Spindle::Network *, const Preferences &)
{
	k_sem_take(&networkStart, K_FOREVER);
}

// In place of Network::Update.
extern "C" void __wrap__ZN7Spindle7Network6UpdateEbj(Spindle::Network *, bool anIsInUse, std::uint32_t)
{
	usedCount += anIsInUse ? 1 : 0;
}

// After the server's own tests, because it can only be started once.
ZTEST_SUITE(webtask, nullptr, Setup, nullptr, nullptr, nullptr);

ZTEST(webtask, test_1_stored_gears_are_used_even_if_wifi_hangs)
{
	zassert_true(port.GetSnapshot().myGears == MakeGears("3,5,1\nLow,1,4\nHigh,1,1\n"));
	zassert_true(GetStoredGears() == MakeGears("3,5,1\nLow,1,4\nHigh,1,1\n"));
	zassert_equal(port.GetSnapshot().myNetwork.myMode, Spindle::NetworkMode::Starting);
	k_sem_give(&networkStart);
	k_msleep(1500);
	zassert_equal(port.GetSnapshot().myNetwork.myMode, Spindle::NetworkMode::None, "there is no Wi-Fi here");
}

ZTEST(webtask, test_2_the_network_knows_that_someone_uses_the_page)
{
	k_msleep(1500);
	usedCount = 0;
	k_msleep(3000);
	zassert_equal(usedCount.load(), 0);
	task.NoteUse();
	task.NoteUse();
	k_msleep(3000);
	zassert_equal(usedCount.load(), 1);
}

ZTEST(webtask, test_2_gears_are_stored_once_the_motor_is_off)
{
	pins.myIsForwardClosed = true;
	k_msleep(200);
	zassert_equal(port.GetSnapshot().myView.myState, State::Running);
	zassert_true(task.SetGears(MakeGears("1,1,0\nOnly,1,2\n")));
	k_msleep(3000);
	zassert_equal(GetStoredGears().myCount, 2U, "not while the motor runs");
	pins.myIsForwardClosed = false;
	k_msleep(4000);
	zassert_true(GetStoredGears() == MakeGears("1,1,0\nOnly,1,2\n"));
	zassert_true(task.GetPreferences().myGears == GetStoredGears());
}

ZTEST(webtask, test_3_other_preferences_keep_the_latest_gears)
{
	Preferences preferences{task.GetPreferences()};
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	zassert_true(task.Store(preferences));
	zassert_str_equal(task.GetPreferences().myNetwork.data(), "Shop");
	zassert_str_equal(Spindle::LoadPreferences().myNetwork.data(), "Shop");
	zassert_true(GetStoredGears() == MakeGears("1,1,0\nOnly,1,2\n"));
}

ZTEST(webtask, test_4_keys_and_version)
{
	const std::uint64_t key{task.MakeKey()};
	zassert_not_equal(key, 0U);
	zassert_not_equal(key, task.MakeKey());
	const std::string version{task.GetVersion()};
	zassert_equal(version.find("spindle-panel native_sim "), 0U, "%s", version.c_str());
	zassert_false(task.WriteFirmware(0U, "x"), "no bootloader here");
	zassert_true(task.GetTimeMs() > 1000U);
}

ZTEST(webtask, test_5_reset_and_restart_wait_until_the_motor_is_off)
{
	Preferences preferences{task.GetPreferences()};
	zassert_true(Spindle::SetPassword(preferences.myPagePassword, "forgotten"));
	zassert_true(task.Store(preferences));

	pins.myIsForwardClosed = true;
	k_msleep(200);
	zassert_equal(port.GetSnapshot().myView.myState, State::Running);
	zassert_false(task.Reset());
	zassert_true(Spindle::IsPassword(Spindle::LoadPreferences().myPagePassword, "forgotten"));
	task.Restart();
	k_msleep(1000);
	zassert_false(isRestarted, "the motor runs");

	pins.myIsForwardClosed = false;
	k_msleep(2000);
	zassert_true(isRestarted);
	zassert_true(task.Reset());
	const Preferences stored{Spindle::LoadPreferences()};
	zassert_true(Spindle::IsPassword(stored.myPagePassword, Preferences::defaultPassword));
	zassert_str_equal(stored.myNetwork.data(), "");
	zassert_true(stored.myGears == MakeGears("1,1,0\nOnly,1,2\n"));
}
