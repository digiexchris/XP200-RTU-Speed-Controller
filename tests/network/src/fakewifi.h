/* SPDX-License-Identifier: MIT */

#ifndef FAKEWIFI_H
#define FAKEWIFI_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A Wi-Fi chip that only remembers what it was told. */
struct fake_wifi_state {
	int connect_count;
	int disconnect_count;
	int access_point_count;
	int security;
	bool is_refusing;
	char ssid[33];
	char psk[65];
};

extern struct fake_wifi_state fake_wifi;

void fake_wifi_set_connected(bool is_connected);

#ifdef __cplusplus
}
#endif

#endif
