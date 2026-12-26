// SPDX-License-Identifier: MIT

// An encoder without a counter in the chip: Zephyr's gpio-qdec driver on emulated pins.

#include <zephyr/drivers/gpio/gpio_emul.h>
#include <zephyr/ztest.h>

#include "panel/gpiopanel.hpp"

using Spindle::GpioPanel;

namespace
{
	const device *const gpio{DEVICE_DT_GET(DT_NODELABEL(gpio0))};
	constexpr gpio_pin_t pinA{1U};
	constexpr gpio_pin_t pinB{2U};
	constexpr std::int32_t edgeTimeMs{5};

	void Set(gpio_pin_t aPin, int aLevel)
	{
		zassert_ok(gpio_emul_input_set(gpio, aPin, aLevel));
		k_msleep(edgeTimeMs);
	}

	// One click of an EC11. Between clicks both contacts are open, so high.
	void Click(gpio_pin_t aFirstPin, gpio_pin_t aSecondPin)
	{
		Set(aFirstPin, 0);
		Set(aSecondPin, 0);
		Set(aFirstPin, 1);
		Set(aSecondPin, 1);
	}

	std::int32_t GetCount(GpioPanel &aPanel)
	{
		return aPanel.Read().myEncoderCount;
	}

	void *Rest()
	{
		Set(pinA, 1);
		Set(pinB, 1);
		return nullptr;
	}

	// Lets the driver go back to waiting for an interrupt.
	void Wait(void *) { k_msleep(500); }
}

ZTEST(gpio_encoder, test_one_click_is_one_step)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	const std::int32_t before{GetCount(panel)};
	Click(pinA, pinB);
	zassert_equal(GetCount(panel) - before, GpioPanel::GetCountsPerStep());
	Click(pinB, pinA);
	zassert_equal(GetCount(panel), before);
}

ZTEST(gpio_encoder, test_clicks_add_up)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	const std::int32_t before{GetCount(panel)};
	for (int i{0}; i < 30; ++i)
	{
		Click(pinB, pinA);
	}
	zassert_equal(GetCount(panel) - before, -30 * GpioPanel::GetCountsPerStep());
}

ZTEST(gpio_encoder, test_bouncing_is_no_movement)
{
	GpioPanel panel{};
	zassert_true(panel.Init());
	const std::int32_t before{GetCount(panel)};
	for (int i{0}; i < 20; ++i)
	{
		Set(pinA, 0);
		Set(pinA, 1);
	}
	zassert_equal(GetCount(panel), before);
}

ZTEST_SUITE(gpio_encoder, nullptr, Rest, Wait, nullptr, nullptr);
