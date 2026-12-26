/* SPDX-License-Identifier: MIT */

#ifndef TESTS_DISPLAY_FAKEDISPLAY_H
#define TESTS_DISPLAY_FAKEDISPLAY_H

#include <stdbool.h>
#include <stdint.h>

#define FAKE_WIDTH 128
#define FAKE_HEIGHT 64

#ifdef __cplusplus
extern "C" {
#endif

/* One bit per pixel. Each byte is 8 pixels down, the lowest bit at the top. */
extern uint8_t fake_pixels[FAKE_WIDTH * FAKE_HEIGHT / 8];
extern volatile uint32_t fake_write_count;
extern volatile uint32_t fake_failing_init_count;
extern volatile uint32_t fake_failing_write_count;
extern volatile bool fake_is_stuck;
extern volatile bool fake_is_on;

#ifdef __cplusplus
}
#endif

#endif
