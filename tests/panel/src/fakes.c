/* SPDX-License-Identifier: MIT */

#include "fakes.h"

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>

uint32_t fake_levels = UINT32_MAX;
uint32_t fake_pulled_up_inputs;
bool fake_is_gpio_failing;
int32_t fake_encoder_count;
bool fake_is_encoder_failing;

static int Configure(const struct device *dev, gpio_pin_t pin, gpio_flags_t flags)
{
	if (fake_is_gpio_failing) {
		return -EIO;
	}
	if ((flags & GPIO_INPUT) && (flags & GPIO_PULL_UP)) {
		fake_pulled_up_inputs |= BIT(pin);
	}
	return 0;
}

static int GetRaw(const struct device *dev, gpio_port_value_t *value)
{
	*value = fake_levels;
	return fake_is_gpio_failing ? -EIO : 0;
}

static DEVICE_API(gpio, gpio_api) = {
	.pin_configure = Configure,
	.port_get_raw = GetRaw,
};

static const struct gpio_driver_config gpio_config = {.port_pin_mask = UINT32_MAX};
static struct gpio_driver_data gpio_data;

DEVICE_DT_DEFINE(DT_NODELABEL(test_gpio), NULL, NULL, &gpio_data, &gpio_config, POST_KERNEL, 50, &gpio_api);

static int32_t fetched_count;

static int Fetch(const struct device *dev, enum sensor_channel channel)
{
	if (fake_is_encoder_failing) {
		return -EIO;
	}
	fetched_count = fake_encoder_count;
	return 0;
}

static int Get(const struct device *dev, enum sensor_channel channel, struct sensor_value *value)
{
	if (channel != SENSOR_CHAN_ENCODER_COUNT) {
		return -ENOTSUP;
	}
	value->val1 = fetched_count;
	value->val2 = 0;
	return 0;
}

static DEVICE_API(sensor, encoder_api) = {
	.sample_fetch = Fetch,
	.channel_get = Get,
};

DEVICE_DT_DEFINE(DT_NODELABEL(test_encoder), NULL, NULL, NULL, NULL, POST_KERNEL, 90, &encoder_api);
