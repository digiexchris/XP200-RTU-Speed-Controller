/* SPDX-License-Identifier: MIT */

#define DT_DRV_COMPAT vnd_fake_wifi

#include "fakewifi.h"

#include <zephyr/net/ethernet.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/wifi_mgmt.h>

#include <string.h>

struct fake_wifi_state fake_wifi;

static struct net_if *wifi_iface;
static scan_result_cb_t scan_cb;
static uint8_t mac[6] = {0x00, 0x00, 0x5E, 0x00, 0x53, 0x01};

static int init(const struct device *dev)
{
	++fake_wifi.init_count;
	return fake_wifi.init_result;
}

static void iface_init(struct net_if *iface)
{
	wifi_iface = iface;
	net_if_set_link_addr(iface, mac, sizeof(mac), NET_LINK_ETHERNET);
	net_eth_set_if_type_wifi(iface);
	ethernet_init(iface);
}

static void copy(const struct wifi_connect_req_params *params)
{
	memset(fake_wifi.ssid, 0, sizeof(fake_wifi.ssid));
	memset(fake_wifi.psk, 0, sizeof(fake_wifi.psk));
	memcpy(fake_wifi.ssid, params->ssid, params->ssid_length);
	if (params->psk != NULL) {
		memcpy(fake_wifi.psk, params->psk, params->psk_length);
	}
	fake_wifi.security = params->security;
}

static int do_connect(const struct device *dev, struct net_if *iface, struct wifi_connect_req_params *params)
{
	++fake_wifi.connect_count;
	copy(params);
	return fake_wifi.is_refusing ? -EIO : 0;
}

static int do_disconnect(const struct device *dev, struct net_if *iface)
{
	++fake_wifi.disconnect_count;
	return 0;
}

static int do_ap_enable(const struct device *dev, struct net_if *iface, struct wifi_connect_req_params *params)
{
	++fake_wifi.access_point_count;
	copy(params);
	return 0;
}

static int do_ap_disable(const struct device *dev, struct net_if *iface)
{
	++fake_wifi.access_point_stop_count;
	return 0;
}

static int do_scan(const struct device *dev, struct net_if *iface, struct wifi_scan_params *params, scan_result_cb_t cb)
{
	++fake_wifi.search_count;
	if (fake_wifi.search_result == 0) {
		scan_cb = cb;
	}
	return fake_wifi.search_result;
}

static int do_send(const struct device *dev, struct net_pkt *pkt)
{
	return 0;
}

static const struct wifi_mgmt_ops ops = {
	.connect = do_connect,
	.disconnect = do_disconnect,
	.ap_enable = do_ap_enable,
	.ap_disable = do_ap_disable,
	.scan = do_scan,
};

static const struct net_wifi_mgmt_offload api = {
	.wifi_iface.iface_api.init = iface_init,
	.wifi_iface.send = do_send,
	.wifi_mgmt_api = &ops,
};

ETH_NET_DEVICE_DT_INST_DEFINE(0, init, NULL, NULL, NULL, CONFIG_WIFI_INIT_PRIORITY, &api, NET_ETH_MTU);

void fake_wifi_set_connected(bool is_connected)
{
	if (is_connected) {
		wifi_mgmt_raise_connect_result_event(wifi_iface, WIFI_STATUS_CONN_SUCCESS);
	} else {
		wifi_mgmt_raise_disconnect_result_event(wifi_iface, WIFI_REASON_DISCONN_UNSPECIFIED);
	}
}

void fake_wifi_find(const char *ssid, int rssi, int security)
{
	struct wifi_scan_result result = {
		.ssid_length = strlen(ssid),
		.rssi = rssi,
		.security = security,
	};

	memcpy(result.ssid, ssid, strlen(ssid));
	scan_cb(wifi_iface, 0, &result);
}

void fake_wifi_finish_search(int status)
{
	scan_cb(wifi_iface, status, NULL);
}

void fake_wifi_let_someone_join(void)
{
	struct wifi_ap_sta_info info = {0};

	wifi_mgmt_raise_ap_sta_connected_event(wifi_iface, &info);
}
