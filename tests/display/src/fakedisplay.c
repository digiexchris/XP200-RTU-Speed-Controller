/* SPDX-License-Identifier: MIT */

#include "fakedisplay.h"

#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>

uint8_t fake_pixels[FAKE_WIDTH * FAKE_HEIGHT / 8];
volatile uint32_t fake_write_count;
volatile uint32_t fake_failing_init_count;
volatile uint32_t fake_failing_write_count;
volatile bool fake_is_stuck;
volatile bool fake_is_on;

static int Init(const struct device *dev)
{
	if (fake_failing_init_count > 0) {
		fake_failing_init_count--;
		return -EIO;
	}
	return 0;
}

static int TurnOn(const struct device *dev)
{
	fake_is_on = true;
	return 0;
}

static int Write(const struct device *dev, const uint16_t x, const uint16_t y,
		 const struct display_buffer_descriptor *desc, const void *buf)
{
	while (fake_is_stuck) {
		k_msleep(1);
	}
	if (fake_failing_write_count > 0) {
		fake_failing_write_count--;
		return -EIO;
	}
	memcpy(fake_pixels, buf, MIN(desc->buf_size, sizeof(fake_pixels)));
	fake_write_count++;
	return 0;
}

/* As the SSD1306 driver reports it. */
static void GetCapabilities(const struct device *dev, struct display_capabilities *caps)
{
	memset(caps, 0, sizeof(*caps));
	caps->x_resolution = FAKE_WIDTH;
	caps->y_resolution = FAKE_HEIGHT;
	caps->supported_pixel_formats = PIXEL_FORMAT_MONO01;
	caps->current_pixel_format = PIXEL_FORMAT_MONO01;
	caps->screen_info = SCREEN_INFO_MONO_VTILED;
}

static DEVICE_API(display, api) = {
	.blanking_off = TurnOn,
	.write = Write,
	.get_capabilities = GetCapabilities,
};

DEVICE_DT_DEFINE(DT_NODELABEL(test_display), Init, NULL, NULL, NULL, POST_KERNEL, 90, &api);
