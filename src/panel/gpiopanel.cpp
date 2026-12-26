// SPDX-License-Identifier: MIT

#include "panel/gpiopanel.hpp"

#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/input/input.h>
#include <zephyr/sys/atomic.h>

#include <array>

#define PANEL_NODE DT_PATH(zephyr_user)

namespace Spindle
{
	namespace
	{
		// Each is active when its contact is closed, except for the e-stop's: that one is
		// normally closed, and active when open.
		constexpr gpio_dt_spec eStopPin GPIO_DT_SPEC_GET(PANEL_NODE, estop_gpios);
		constexpr gpio_dt_spec forwardPin GPIO_DT_SPEC_GET(PANEL_NODE, forward_gpios);
		constexpr gpio_dt_spec reversePin GPIO_DT_SPEC_GET(PANEL_NODE, reverse_gpios);
		constexpr gpio_dt_spec jogForwardPin GPIO_DT_SPEC_GET(PANEL_NODE, jog_forward_gpios);
		constexpr gpio_dt_spec jogReversePin GPIO_DT_SPEC_GET(PANEL_NODE, jog_reverse_gpios);
		constexpr gpio_dt_spec alarmClearPin GPIO_DT_SPEC_GET(PANEL_NODE, alarm_clear_gpios);
		constexpr gpio_dt_spec holdPin GPIO_DT_SPEC_GET(PANEL_NODE, hold_gpios);

		// The gear buttons are optional.
#if DT_NODE_HAS_PROP(PANEL_NODE, next_gear_gpios) && DT_NODE_HAS_PROP(PANEL_NODE, previous_gear_gpios)
		constexpr std::array<gpio_dt_spec, 2U> gearPins{gpio_dt_spec GPIO_DT_SPEC_GET(PANEL_NODE, next_gear_gpios), gpio_dt_spec GPIO_DT_SPEC_GET(PANEL_NODE, previous_gear_gpios)};
#else
		constexpr std::array<gpio_dt_spec, 0U> gearPins{};
#endif

#if DT_NODE_HAS_PROP(PANEL_NODE, encoder)
		const device *const encoder{DEVICE_DT_GET(DT_PHANDLE(PANEL_NODE, encoder))};
		constexpr std::uint8_t countsPerStep{DT_PROP(PANEL_NODE, encoder_counts_per_step)};

		bool IsEncoderReady()
		{
			return device_is_ready(encoder);
		}

#if DT_NODE_HAS_COMPAT(DT_PHANDLE(PANEL_NODE, encoder), gpio_qdec)
		// The chip has no counter for it, so Zephyr reads the pins and reports each movement.
		atomic_t movement ATOMIC_INIT(0);

		void AddMovement(input_event *anEvent, void *)
		{
			if (static_cast<std::uint32_t>(anEvent->type) == static_cast<std::uint32_t>(INPUT_EV_REL))
			{
				static_cast<void>(atomic_add(&movement, static_cast<atomic_val_t>(anEvent->value)));
			}
		}
		INPUT_CALLBACK_DEFINE(DEVICE_DT_GET(DT_PHANDLE(PANEL_NODE, encoder)), AddMovement, nullptr);

		bool ReadEncoder(sensor_value &aCount)
		{
			aCount.val1 = static_cast<std::int32_t>(atomic_get(&movement));
			return true;
		}
#else
		bool ReadEncoder(sensor_value &aCount)
		{
			return (sensor_sample_fetch(encoder) == 0) && (sensor_channel_get(encoder, SENSOR_CHAN_ENCODER_COUNT, &aCount) == 0);
		}
#endif
#else
		// native_sim has no encoder.
		constexpr std::uint8_t countsPerStep{1U};

		bool IsEncoderReady()
		{
			return true;
		}

		bool ReadEncoder(sensor_value &)
		{
			return false;
		}
#endif

		bool IsActive(const gpio_dt_spec &aPin, bool &anIsFailed)
		{
			const std::int32_t level{gpio_pin_get_dt(&aPin)};
			anIsFailed = anIsFailed || (level < 0);
			return level > 0;
		}
	}

	bool GpioPanel::Init()
	{
		bool isReady{IsEncoderReady()};
		for (const gpio_dt_spec *const pin : std::array<const gpio_dt_spec *, 7U>{&eStopPin, &forwardPin, &reversePin, &jogForwardPin, &jogReversePin, &alarmClearPin, &holdPin})
		{
			isReady = isReady && gpio_is_ready_dt(pin) && (gpio_pin_configure_dt(pin, static_cast<gpio_flags_t>(GPIO_INPUT)) == 0);
		}
		for (const gpio_dt_spec &pin : gearPins)
		{
			isReady = isReady && gpio_is_ready_dt(&pin) && (gpio_pin_configure_dt(&pin, static_cast<gpio_flags_t>(GPIO_INPUT)) == 0);
		}
		myIsReady = isReady;
		return myIsReady;
	}

	Pins GpioPanel::Read()
	{
		// If the encoder can't be read, it stays where it was. A jump would change the speed.
		sensor_value count{};
		if (ReadEncoder(count))
		{
			myEncoderCount = count.val1;
		}

		bool isFailed{!myIsReady};
		Pins pins{};
		pins.myEncoderCount = myEncoderCount;
		pins.myIsForwardClosed = IsActive(forwardPin, isFailed);
		pins.myIsReverseClosed = IsActive(reversePin, isFailed);
		pins.myIsJogForwardClosed = IsActive(jogForwardPin, isFailed);
		pins.myIsJogReverseClosed = IsActive(jogReversePin, isFailed);
		pins.myIsAlarmClearClosed = IsActive(alarmClearPin, isFailed);
		pins.myIsHoldClosed = IsActive(holdPin, isFailed);
		if constexpr (!gearPins.empty())
		{
			pins.myIsNextGearClosed = IsActive(gearPins.front(), isFailed);
			pins.myIsPreviousGearClosed = IsActive(gearPins.back(), isFailed);
		}
		pins.myIsEStopOpen = IsActive(eStopPin, isFailed);
		pins.myIsEStopOpen = pins.myIsEStopOpen || isFailed;
		return pins;
	}

	std::uint8_t GpioPanel::GetCountsPerStep() noexcept
	{
		return countsPerStep;
	}
}
