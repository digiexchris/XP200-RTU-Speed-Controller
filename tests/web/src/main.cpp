// SPDX-License-Identifier: MIT

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include "web/logstore.hpp"
#include "web/preferencestore.hpp"

#include <string>

LOG_MODULE_REGISTER(shop, LOG_LEVEL_INF);

using Spindle::Preferences;

namespace
{
	class TextSink final : public Spindle::Sink
	{
	public:
		void Write(std::string_view aText) override { myText += aText; }
		std::string myText{};
	};

	std::uint32_t ReadAll(std::uint32_t aPosition, std::string &aText)
	{
		TextSink sink{};
		std::uint32_t position{aPosition};
		std::uint32_t last{0U};
		do
		{
			last = position;
			position = Spindle::ReadLog(position, sink);
		} while (position != last);
		aText = sink.myText;
		return position;
	}

	// The simulated flash is a file, which an earlier run may have left.
	void *EraseStore()
	{
		const flash_area *area{nullptr};
		zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &area));
		zassert_ok(flash_area_flatten(area, 0, area->fa_size));
		flash_area_close(area);
		return nullptr;
	}
}

ZTEST_SUITE(logging, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(store, nullptr, EraseStore, nullptr, nullptr, nullptr);

ZTEST(logging, test_log_can_be_read_from_a_position)
{
	std::string text{};
	const std::uint32_t before{ReadAll(0U, text)};
	LOG_INF("Chuck key %d", 42);
	k_msleep(1500);
	const std::uint32_t after{ReadAll(before, text)};
	zassert_not_equal(text.find("shop: Chuck key 42\n"), std::string::npos, "%s", text.c_str());
	zassert_equal(after - before, text.size());
	zassert_equal(text.find('\x1B'), std::string::npos, "no colours");
	zassert_equal(text.find('\r'), std::string::npos);
	zassert_equal(ReadAll(after, text), after);
	zassert_true(text.empty());
	zassert_equal(ReadAll(after + 1000U, text), after, "after a restart, the page's position is too high");
	zassert_not_equal(text.find("Chuck key 42"), std::string::npos, "so it gets everything");
}

ZTEST(logging, test_only_the_end_is_kept)
{
	for (int i{0}; i < 400; ++i)
	{
		LOG_INF("Pass %d", i);
		if ((i % 10) == 0)
		{
			k_msleep(20);
		}
	}
	k_msleep(1500);
	std::string text{};
	static_cast<void>(ReadAll(0U, text));
	zassert_equal(text.find("Pass 0\n"), std::string::npos);
	zassert_not_equal(text.find("Pass 399\n"), std::string::npos);
	zassert_between_inclusive(text.size(), 4000U, 16384U);
	zassert_equal(text.front(), '[', "starts at the start of a line");

	TextSink sink{};
	static_cast<void>(Spindle::ReadLog(0U, sink));
	zassert_true(sink.myText.size() <= 4096U, "one answer isn't larger than this");
}

ZTEST(store, test_preferences_there_and_back)
{
	const Preferences defaults{Spindle::LoadPreferences()};
	zassert_equal(defaults.myNetwork[0], '\0');
	zassert_true(Spindle::IsPassword(defaults.myPagePassword, Preferences::defaultPassword));
	zassert_equal(defaults.myGears.myCount, 0U);

	Preferences preferences{};
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	zassert_true(Spindle::SetPassword(preferences.myPagePassword, "my secret"));
	zassert_true(Spindle::SetPassword(preferences.myAccessPointPassword, "tungsten"));
	preferences.myGears = Spindle::ParseGears("3,5,1\nLow,1,4\nHigh,1,1\n").value_or(Spindle::Gears{});
	zassert_true(Spindle::StorePreferences(preferences));

	const Preferences loaded{Spindle::LoadPreferences()};
	zassert_str_equal(loaded.myNetwork.data(), "Shop");
	zassert_str_equal(loaded.myNetworkPassword.data(), "carbide insert");
	zassert_true(Spindle::IsPassword(loaded.myPagePassword, "my secret"));
	zassert_true(Spindle::IsPassword(loaded.myAccessPointPassword, "tungsten"));
	zassert_equal(loaded.myGears.myCount, 2U);
	zassert_equal(loaded.myGears.mySelected, 1U);
	zassert_equal(loaded.myGears.myReduction.myInputTurns, 5U);

	// Also emptying them works.
	zassert_true(Spindle::StorePreferences(Preferences{}));
	const Preferences cleared{Spindle::LoadPreferences()};
	zassert_equal(cleared.myNetwork[0], '\0');
	zassert_equal(cleared.myGears.myCount, 0U);
}
