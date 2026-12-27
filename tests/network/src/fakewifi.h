/* SPDX-License-Identifier: MIT */

#ifndef FAKEWIFI_H
#define FAKEWIFI_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A Wi-Fi chip that only remembers what it was told. */
struct fake_wifi_state {
	int init_count;
	int init_result; /* what starting it returns */
	int connect_count;
	int disconnect_count;
	int access_point_count;
	int access_point_stop_count;
	int search_count;
	int search_result; /* what starting to search returns */
	int security;
	bool is_refusing;
	char ssid[33];
	char psk[65];
};

extern struct fake_wifi_state fake_wifi;

void fake_wifi_set_connected(bool is_connected);
void fake_wifi_find(const char *ssid, int rssi, int security);
void fake_wifi_finish_search(int status);
void fake_wifi_let_someone_join(void);

#ifdef __cplusplus
}
#endif

#endif
