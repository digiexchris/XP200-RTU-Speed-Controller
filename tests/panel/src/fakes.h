/* SPDX-License-Identifier: MIT */

#ifndef TESTS_PANEL_FAKES_H
#define TESTS_PANEL_FAKES_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The level of each pin: 1 is high, as with a pull-up and an open contact. */
extern uint32_t fake_levels;
extern uint32_t fake_pulled_up_inputs;
extern bool fake_is_gpio_failing;
extern int32_t fake_encoder_count;
extern bool fake_is_encoder_failing;

#ifdef __cplusplus
}
#endif

#endif
