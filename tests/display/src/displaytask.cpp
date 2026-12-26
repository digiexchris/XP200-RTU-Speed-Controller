// SPDX-License-Identifier: MIT

#include <zephyr/logging/log_backend.h>
#include <zephyr/ztest.h>

#include "display/displaytask.hpp"
#include "fakedisplay.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <string_view>

using Spindle::DisplayTask;
using Spindle::State;
using Spindle::View;

namespace
{
	using Pixels = std::array<std::uint8_t, sizeof(fake_pixels)>;

	// One task for all tests, as in the firmware. The first test is the power-up.
	DisplayTask task{DEVICE_DT_GET(DT_NODELABEL(test_display))};

	// Counts what the display task writes to the log.
	std::atomic<int> reportCount{0};

	void CountReport(const log_backend *const, log_msg_generic *aMessage)
	{
		const auto *const source{static_cast<const log_source_const_data *>(log_msg_get_source(&aMessage->log))};
		if ((source != nullptr) && (std::string_view{source->name} == "display"))
		{
			++reportCount;
		}
	}

	void Panic(const log_backend *const) {}

	const log_backend_api countingApi{.process = CountReport, .panic = Panic};
	LOG_BACKEND_DEFINE(countingBackend, countingApi, true);

	View MakeView(State aState, std::int16_t aSpeed)
	{
		View view{};
		view.myState = aState;
		view.mySpeed = aSpeed;
		view.mySelectedSpeed = 1250;
		view.myIsConnected = true;
		return view;
	}

	Pixels GetPixels()
	{
		Pixels pixels{};
		std::copy_n(fake_pixels, pixels.size(), pixels.begin());
		return pixels;
	}

	bool IsBlank(std::size_t aFirstRow, std::size_t aRowCount)
	{
		const std::uint8_t *const begin{&fake_pixels[aFirstRow * FAKE_WIDTH / 8U]};
		return std::all_of(begin, begin + (aRowCount * FAKE_WIDTH / 8U), [](std::uint8_t aByte)
						   { return aByte == 0U; });
	}

	void PrintPixels()
	{
		for (int y{0}; y < FAKE_HEIGHT; ++y)
		{
			printk("|");
			for (int x{0}; x < FAKE_WIDTH; ++x)
			{
				printk("%c", ((fake_pixels[((y / 8) * FAKE_WIDTH) + x] >> (y % 8)) & 1) != 0 ? '#' : ' ');
			}
			printk("|\n");
		}
	}

	void *PowerUp()
	{
		fake_failing_init_count = 2;
		task.Start();
		task.Publish(MakeView(State::Running, 1200));
		k_msleep(500);
		zassert_equal(fake_write_count, 0, "the display isn't there yet");
		k_msleep(3000);
		zassert_true(fake_is_on);
		zassert_equal(fake_write_count, 1, "a display that is connected later works");
		zassert_equal(reportCount, 1, "two failures, reported once");
		return nullptr;
	}

	void Reset(void *)
	{
		fake_is_stuck = false;
		fake_failing_write_count = 0;
		k_msleep(1500);
	}
}

ZTEST(display_task, test_draws_three_lines)
{
	task.Publish(MakeView(State::Running, 1201));
	k_msleep(300);
	PrintPixels();
	zassert_false(IsBlank(0, 24));
	zassert_false(IsBlank(24, 24));
	zassert_false(IsBlank(48, 16));
}

ZTEST(display_task, test_old_text_is_removed)
{
	task.Publish(MakeView(State::Stopped, 0));
	k_msleep(300);
	const Pixels before{GetPixels()};
	task.Publish(MakeView(State::Stopping, 4999));
	k_msleep(300);
	zassert_true(GetPixels() != before);
	task.Publish(MakeView(State::Stopped, 0));
	k_msleep(300);
	zassert_true(GetPixels() == before);
}

ZTEST(display_task, test_draws_only_changes)
{
	task.Publish(MakeView(State::Running, 10));
	k_msleep(300);
	const std::uint32_t before{fake_write_count};
	for (int i{0}; i < 100; ++i)
	{
		task.Publish(MakeView(State::Running, 10));
		k_msleep(10);
	}
	zassert_equal(fake_write_count, before);
}

ZTEST(display_task, test_draws_at_most_ten_times_a_second)
{
	task.Publish(MakeView(State::Running, 9));
	k_msleep(300);
	const std::uint32_t before{fake_write_count};
	const std::int64_t start{k_uptime_get()};
	for (std::int16_t i{0}; i < 100; ++i)
	{
		task.Publish(MakeView(State::Running, i));
		k_msleep(10);
	}
	const std::uint32_t mostDrawn{(static_cast<std::uint32_t>(k_uptime_get() - start) / 100U) + 1U};
	zassert_between_inclusive(fake_write_count - before, 5, mostDrawn);
}

ZTEST(display_task, test_stuck_display_does_not_hold_up_the_publisher)
{
	task.Publish(MakeView(State::Stopped, 0));
	k_msleep(300);
	const Pixels stopped{GetPixels()};

	fake_is_stuck = true;
	const std::int64_t start{k_uptime_get()};
	for (std::int16_t i{1}; i < 1000; ++i)
	{
		task.Publish(MakeView(State::Running, i));
	}
	task.Publish(MakeView(State::Stopped, 0));
	zassert_true((k_uptime_get() - start) <= 10);
	k_msleep(300);

	// Draws the last view once the display works again.
	fake_is_stuck = false;
	k_msleep(300);
	zassert_true(GetPixels() == stopped);
}

ZTEST(display_task, test_failed_drawing_is_tried_again)
{
	fake_failing_write_count = 1;
	const std::uint32_t before{fake_write_count};
	task.Publish(MakeView(State::Alarm, 0));
	k_msleep(300);
	zassert_equal(fake_write_count, before);
	k_msleep(1500);
	zassert_equal(fake_write_count, before + 1U);
}

ZTEST(display_task, test_each_failure_is_reported_once)
{
	const int before{reportCount};
	fake_failing_write_count = 3;
	task.Publish(MakeView(State::Running, 77));
	k_msleep(5000);
	zassert_equal(fake_failing_write_count, 0);
	zassert_equal(reportCount, before + 1);

	// It has worked since, so this is a new failure.
	fake_failing_write_count = 2;
	task.Publish(MakeView(State::Running, 78));
	k_msleep(4000);
	zassert_equal(reportCount, before + 2);
}

ZTEST_SUITE(display_task, nullptr, PowerUp, Reset, nullptr, nullptr);
