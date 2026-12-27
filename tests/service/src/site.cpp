// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "fakebackend.hpp"
#include "service/site.hpp"

#include <string>
#include <utility>

using Spindle::Gears;
using Spindle::Preferences;
using Spindle::Snapshot;
using Spindle::State;
using Spindle::Status;

namespace
{
	class FakeHost final : public Spindle::Host
	{
	public:
		Spindle::Backend &GetBackend() override { return myBackend; }
		bool SetGears(const Gears &someGears) override
		{
			myBackend.mySnapshot.myGears = someGears;
			return true;
		}
		Preferences GetPreferences() override { return myPreferences; }
		bool Store(const Preferences &somePreferences) override
		{
			++myStoreCount;
			myPreferences = somePreferences;
			return true;
		}
		void WriteNetworks(Spindle::Sink &aSink) override { aSink.Write("-45,secured,Shop\n"); }
		void NoteUse() override { ++myUseCount; }
		std::uint32_t ReadLog(std::uint32_t aPosition, Spindle::Sink &aSink) override
		{
			aSink.Write("a line\n");
			return aPosition + 7U;
		}
		bool WriteFirmware(std::uint32_t aPosition, std::string_view someBytes) override
		{
			myFirmware.resize(aPosition);
			myFirmware += someBytes;
			return true;
		}
		bool FinishFirmware() override { return myIsFirmwareGood; }
		void NoteLogin() override { ++myLoginCount; }
		void Restart() override { ++myRestartCount; }
		std::uint64_t MakeKey() override { return myNextKey++; }
		std::uint32_t GetTimeMs() override { return myTimeMs; }
		std::string_view GetVersion() override { return "1.2.3"; }

		Preferences myPreferences{};
		FakeBackend myBackend{};
		std::string myFirmware{};
		std::uint64_t myNextKey{0x1234U};
		std::uint32_t myTimeMs{1000U};
		int myStoreCount{0};
		int myLoginCount{0};
		int myUseCount{0};
		int myRestartCount{0};
		bool myIsFirmwareGood{true};
	};

	class Bench
	{
	public:
		Bench()
		{
			myHost.myBackend.mySnapshot.myView.myIsConnected = true;
		}

		// With the user's own password, unless told otherwise.
		void LogIn(std::string_view aPassword = "my secret")
		{
			zassert_true(Spindle::SetPassword(myHost.myPreferences.myPagePassword, aPassword));
			zassert_equal(Ask("/login", aPassword), Status::Done);
			myKey = myText;
		}

		Status Ask(std::string_view aPath, std::string_view aBody = "")
		{
			Text sink{};
			const Status status{mySite.Respond(aPath, myKey, aBody, sink)};
			myText = sink.myText;
			return status;
		}

		bool Has(std::string_view aText) const { return myText.find(aText) != std::string::npos; }

		FakeHost myHost{};
		Spindle::Site mySite{myHost};
		std::string myKey{};
		std::string myText{};
	};
}

ZTEST_SUITE(site, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(preferences, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(preferences, test_defaults)
{
	const Preferences preferences{};
	zassert_equal(preferences.myNetwork[0], '\0');
	zassert_true(Spindle::IsPassword(preferences.myPagePassword, Preferences::defaultPassword));
	zassert_true(Spindle::IsPassword(preferences.myAccessPointPassword, Preferences::defaultPassword));
	zassert_false(Spindle::IsPassword(preferences.myPagePassword, "xp200-pane"));
	zassert_false(Spindle::IsPassword(preferences.myPagePassword, "xp200-panelx"));
	zassert_false(Spindle::IsPassword(preferences.myPagePassword, ""));
}

ZTEST(preferences, test_what_is_allowed)
{
	Preferences preferences{};
	zassert_true(Spindle::SetPassword(preferences.myPagePassword, "12345678"));
	zassert_true(Spindle::IsPassword(preferences.myPagePassword, "12345678"));
	zassert_false(Spindle::SetPassword(preferences.myPagePassword, "1234567"));
	zassert_false(Spindle::SetPassword(preferences.myPagePassword, std::string(64U, 'x')));
	zassert_false(Spindle::SetPassword(preferences.myPagePassword, "1234\n5678"));
	zassert_true(Spindle::IsPassword(preferences.myPagePassword, "12345678"), "unchanged");
	zassert_true(Spindle::SetPassword(preferences.myPagePassword, std::string(63U, 'x')));

	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	zassert_str_equal(preferences.myNetwork.data(), "Shop");
	zassert_str_equal(preferences.myNetworkPassword.data(), "carbide insert");
	zassert_false(Spindle::SetNetwork(preferences, "Shop", "short"));
	zassert_false(Spindle::SetNetwork(preferences, std::string(33U, 'x'), "carbide insert"));
	zassert_false(Spindle::SetNetwork(preferences, "Sh\top", "carbide insert"));
	zassert_str_equal(preferences.myNetwork.data(), "Shop", "unchanged");
	zassert_true(Spindle::SetNetwork(preferences, "Open", ""), "a network without a password");
	zassert_equal(preferences.myNetworkPassword[0], '\0');
	zassert_true(Spindle::SetNetwork(preferences, "", ""), "back to the access point");
	zassert_equal(preferences.myNetwork[0], '\0');
}

ZTEST(site, test_nothing_without_the_password)
{
	Bench bench{};
	for (const char *const path : {"/state", "/run", "/parameters", "/gears", "/log", "/password", "/network", "/networks", "/access-point", "/firmware", "/firmware-end", "/restart", "/logout"})
	{
		zassert_equal(bench.Ask(path), Status::LoggedOut, "%s", path);
		zassert_true(bench.myText.empty());
	}
	bench.myKey = "0000000000000000";
	zassert_equal(bench.Ask("/state"), Status::LoggedOut);
	bench.myKey = "";
	zassert_equal(bench.Ask("/login", "wrong"), Status::Forbidden);
	zassert_equal(bench.myHost.myLoginCount, 0);

	bench.LogIn();
	zassert_equal(bench.myKey.size(), 16U);
	zassert_equal(bench.Ask("/state"), Status::Done);
	zassert_equal(bench.myHost.myLoginCount, 1);
	zassert_equal(bench.Ask("/nonsense"), Status::Unknown);
	zassert_equal(bench.Ask("/logout"), Status::Done);
	zassert_equal(bench.Ask("/state"), Status::LoggedOut);
}

ZTEST(site, test_guessing_is_slow)
{
	Bench bench{};
	for (int i{0}; i < 5; ++i)
	{
		zassert_equal(bench.Ask("/login", "wrong"), Status::Forbidden);
	}
	zassert_equal(bench.Ask("/login", Preferences::defaultPassword), Status::TooManyTries);
	bench.myHost.myTimeMs += 30001U;
	zassert_equal(bench.Ask("/login", Preferences::defaultPassword), Status::Done);
}

ZTEST(site, test_default_password_only_lets_you_look)
{
	Bench bench{};
	bench.LogIn(Preferences::defaultPassword);
	zassert_equal(bench.Ask("/state"), Status::Done);
	zassert_true(bench.Has("\"newPassword\":true"));
	zassert_equal(bench.Ask("/log", "0"), Status::Done);
	zassert_equal(bench.Ask("/gears"), Status::Done);
	zassert_equal(bench.Ask("/run", "help"), Status::Done);
	zassert_false(bench.Has("setup"));
	zassert_equal(bench.Ask("/run", "setup on"), Status::Refused);

	zassert_equal(bench.Ask("/parameters", "75,3000"), Status::Forbidden);
	zassert_equal(bench.Ask("/gears", "1,1,0\n"), Status::Forbidden);
	zassert_equal(bench.Ask("/network", "Shop\ncarbide insert"), Status::Forbidden);
	zassert_equal(bench.Ask("/access-point", "carbide insert"), Status::Forbidden);
	zassert_equal(bench.Ask("/firmware", "00000000x"), Status::Forbidden);
	zassert_equal(bench.Ask("/firmware-end"), Status::Forbidden);
	zassert_equal(bench.Ask("/restart"), Status::Forbidden);
	zassert_equal(bench.myHost.myStoreCount, 0);
	zassert_equal(bench.myHost.myRestartCount, 0);
	zassert_true(bench.myHost.myBackend.myOrders.empty());
}

ZTEST(site, test_change_password)
{
	Bench bench{};
	bench.LogIn(Preferences::defaultPassword);
	const std::string oldKey{bench.myKey};
	zassert_equal(bench.Ask("/password", "wrong one\nmy secret"), Status::Forbidden);
	zassert_equal(bench.Ask("/password", "xp200-panel\nshort"), Status::Refused);
	zassert_equal(bench.Ask("/password", "xp200-panel\nxp200-panel"), Status::Refused, "that's no change");
	zassert_equal(bench.myHost.myStoreCount, 0);

	zassert_equal(bench.Ask("/password", "xp200-panel\nmy secret"), Status::Done);
	bench.myKey = bench.myText;
	zassert_true(Spindle::IsPassword(bench.myHost.myPreferences.myPagePassword, "my secret"));
	zassert_equal(bench.Ask("/state"), Status::Done);
	zassert_true(bench.Has("\"newPassword\":false"));
	zassert_equal(bench.Ask("/run", "setup on"), Status::Done);

	bench.myKey = oldKey;
	zassert_equal(bench.Ask("/state"), Status::LoggedOut, "everyone else has to log in again");
}

ZTEST(site, test_wrong_old_passwords_count_as_guesses)
{
	Bench bench{};
	bench.LogIn();
	for (int i{0}; i < 5; ++i)
	{
		zassert_equal(bench.Ask("/password", "wrong one\nanother one"), Status::Forbidden);
	}
	zassert_equal(bench.Ask("/password", "my secret\nanother one"), Status::TooManyTries);
}

ZTEST(site, test_state)
{
	Bench bench{};
	bench.LogIn();
	Snapshot &snapshot{bench.myHost.myBackend.mySnapshot};
	snapshot.myView.myState = State::Running;
	snapshot.myView.mySpeed = -120;
	snapshot.myView.mySelectedSpeed = 150;
	snapshot.myView.mySpeedPercent = 30;
	snapshot.myView.myJogPercent = 10;
	snapshot.myView.myDetail = 4U;
	snapshot.myView.myAdvice = Spindle::Advice::PressClear;
	snapshot.myView.myIsReversed = true;
	snapshot.myIsRestartNeeded = true;
	bench.myHost.myBackend.myChanges.myIsPending = true;
	snapshot.myGears.mySelected = 2U;
	snapshot.myLongestPassMs = 31U;
	zassert_equal(bench.Ask("/state"), Status::Done);
	zassert_str_equal(bench.myText.c_str(),
					  "{\"state\":\"running\",\"advice\":\"clear\",\"detail\":4,\"speed\":-120,\"selected\":150,\"percent\":30,\"jog\":10,\"gear\":2,"
					  "\"longestPassMs\":31,\"connected\":true,\"reversed\":true,\"manual\":false,\"restart\":true,\"pending\":true,"
					  "\"newPassword\":false,\"version\":\"1.2.3\"}");
}

// All at once, so that a lost connection can't leave the drive with half of them.
ZTEST(site, test_parameters)
{
	Bench bench{};
	bench.LogIn();
	zassert_equal(bench.Ask("/parameters", "75,3000\n61,200\n"), Status::Done);
	zassert_equal(bench.myHost.myBackend.myChanges.myCount, 2U);
	zassert_equal(bench.myHost.myBackend.myChanges.myChanges[1].myConfig, 200);
	zassert_equal(bench.Ask("/parameters", "nonsense"), Status::Refused);
	zassert_false(bench.myText.empty());
	zassert_equal(bench.Ask("/parameters", "100,1"), Status::Refused, "the e-stop's input");
	zassert_equal(bench.myHost.myBackend.mySaveCount, 1);
}

ZTEST(site, test_nobody_moves_the_motor)
{
	Bench bench{};
	bench.LogIn();
	zassert_equal(bench.Ask("/drive", "take"), Status::Unknown);
	for (const char *const command : {"manual on", "run 10", "raw 06 00 62 00 01", "write 98 1", "clear"})
	{
		zassert_equal(bench.Ask("/run", command), Status::Refused, "%s", command);
	}
	zassert_true(bench.myHost.myBackend.myOrders.empty());
	zassert_equal(bench.myHost.myBackend.myAskCount, 0);
}

ZTEST(site, test_gears)
{
	Bench bench{};
	bench.LogIn();
	zassert_equal(bench.Ask("/gears", "3,5,1\nLow,1,4\nHigh,1,1\n"), Status::Done);
	zassert_equal(bench.myHost.myBackend.mySnapshot.myGears.mySelected, 1U);
	zassert_equal(bench.Ask("/gears"), Status::Done);
	zassert_str_equal(bench.myText.c_str(), "3,5,1\nLow,1,4\nHigh,1,1\n");
	zassert_equal(bench.Ask("/gears", "nonsense"), Status::Refused);
}

ZTEST(site, test_network)
{
	Bench bench{};
	bench.LogIn();
	zassert_equal(bench.Ask("/network", "Shop\ncarbide insert"), Status::Done);
	zassert_str_equal(bench.myHost.myPreferences.myNetwork.data(), "Shop");
	zassert_equal(bench.Ask("/network"), Status::Done);
	zassert_str_equal(bench.myText.c_str(), "none\n\nShop", "never the password");
	Spindle::NetworkStatus &status{bench.myHost.myBackend.mySnapshot.myNetwork};
	status.myMode = Spindle::NetworkMode::AccessPoint;
	status.myAddress = {192U, 168U, 4U, 1U};
	zassert_equal(bench.Ask("/network"), Status::Done);
	zassert_str_equal(bench.myText.c_str(), "access point\n192.168.4.1\nShop");
	for (const auto &[mode, name] : {std::pair{Spindle::NetworkMode::Starting, "starting"}, std::pair{Spindle::NetworkMode::Joining, "joining"}, std::pair{Spindle::NetworkMode::Joined, "joined"}})
	{
		status.myMode = mode;
		zassert_equal(bench.Ask("/network"), Status::Done);
		zassert_equal(bench.myText.find(name), 0U, "%s", bench.myText.c_str());
	}
	zassert_equal(bench.Ask("/network", "Shop\nshort"), Status::Refused);
	zassert_equal(bench.Ask("/network", "\n"), Status::Done);
	zassert_equal(bench.myHost.myPreferences.myNetwork[0], '\0');
	zassert_equal(bench.Ask("/access-point", "tungsten"), Status::Done);
	zassert_true(Spindle::IsPassword(bench.myHost.myPreferences.myAccessPointPassword, "tungsten"));
	zassert_equal(bench.Ask("/access-point", "x"), Status::Refused);
}

ZTEST(site, test_nothing_is_stored_while_the_motor_is_in_use)
{
	// Writing to the flash stops the whole program for a moment.
	for (const State state : {State::Running, State::Jogging, State::Stopping, State::Holding})
	{
		Bench bench{};
		bench.LogIn();
		bench.myHost.myBackend.mySnapshot.myView.myState = state;
		zassert_equal(bench.Ask("/network", "Shop\ncarbide insert"), Status::NotNow);
		zassert_equal(bench.Ask("/access-point", "carbide insert"), Status::NotNow);
		zassert_equal(bench.Ask("/password", "my secret\nanother one"), Status::NotNow);
		zassert_equal(bench.Ask("/restart"), Status::NotNow);
		zassert_equal(bench.myHost.myStoreCount, 0);
		zassert_equal(bench.myHost.myRestartCount, 0);
		zassert_equal(bench.Ask("/gears", "1,1,0\nLow,1,2\n"), Status::Done, "stored later");
	}
}

ZTEST(site, test_log)
{
	Bench bench{};
	bench.LogIn();
	zassert_equal(bench.Ask("/log", "100"), Status::Done);
	zassert_str_equal(bench.myText.c_str(), "a line\n\n107", "the last line is the next position");
	zassert_equal(bench.Ask("/log", "x"), Status::Refused);
}

ZTEST(site, test_commands)
{
	Bench bench{};
	bench.LogIn();
	zassert_equal(bench.Ask("/run", "help"), Status::Done);
	zassert_true(bench.Has("setup"));
	zassert_false(bench.Has("write"), "only for the console");
	zassert_equal(bench.Ask("/run", "nonsense"), Status::Refused);
	zassert_true(bench.Has("Unknown command"));
}

ZTEST(site, test_firmware)
{
	Bench bench{};
	bench.LogIn();
	zassert_equal(bench.Ask("/firmware", "00000000abc"), Status::NotNow, "needs setup mode");
	zassert_equal(bench.Ask("/firmware-end"), Status::NotNow);
	bench.myHost.myBackend.mySnapshot.myView.myState = State::Setup;
	zassert_equal(bench.Ask("/firmware", std::string_view{"00000000a\0c", 11U}), Status::Done);
	zassert_equal(bench.Ask("/firmware", "00000003def"), Status::Done);
	zassert_true(bench.myHost.myFirmware == std::string_view("a\0cdef", 6U));
	zassert_equal(bench.Ask("/firmware", "0000006x"), Status::Refused);
	zassert_equal(bench.Ask("/firmware", "00000006"), Status::Refused, "nothing in it");
	zassert_equal(bench.Ask("/firmware-end"), Status::Done);
	bench.myHost.myIsFirmwareGood = false;
	zassert_equal(bench.Ask("/firmware-end"), Status::Refused);
	zassert_equal(bench.Ask("/restart"), Status::Done);
	zassert_equal(bench.myHost.myRestartCount, 1);
}

ZTEST(site, test_networks_in_range)
{
	Bench bench{};
	bench.LogIn(Preferences::defaultPassword);
	zassert_equal(bench.Ask("/networks"), Status::Done);
	zassert_str_equal(bench.myText.c_str(), "-45,secured,Shop\n");
}

// The panel doesn't leave its own network then.
ZTEST(site, test_notes_that_someone_uses_the_page)
{
	Bench bench{};
	zassert_equal(bench.Ask("/login", "wrong"), Status::Forbidden);
	zassert_equal(bench.myHost.myUseCount, 1, "someone is trying to");
	bench.LogIn();
	zassert_equal(bench.Ask("/state"), Status::Done);
	zassert_equal(bench.myHost.myUseCount, 3);
}
