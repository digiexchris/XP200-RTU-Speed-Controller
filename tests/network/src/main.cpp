// SPDX-License-Identifier: MIT

#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/ztest.h>

#include "fakewifi.h"
#include "web/network.hpp"

#include <array>

using Spindle::Network;
using Spindle::Preferences;

namespace
{
	Network network{};
	Preferences preferences{};

	void Before(void *)
	{
		fake_wifi = fake_wifi_state{};
		preferences = Preferences{};
	}

	void SetConnected(bool anIsConnected)
	{
		fake_wifi_set_connected(anIsConnected);
		k_msleep(50);
	}
}

ZTEST_SUITE(network, nullptr, nullptr, Before, nullptr, nullptr);

// In this order: the access point stays on.

ZTEST(network, test_1_joins_the_users_network)
{
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	network.Start(preferences);
	network.Update(0U);
	zassert_equal(fake_wifi.connect_count, 1);
	zassert_str_equal(fake_wifi.ssid, "Shop");
	zassert_str_equal(fake_wifi.psk, "carbide insert");
	zassert_equal(fake_wifi.security, WIFI_SECURITY_TYPE_PSK);

	SetConnected(true);
	network.Update(1000U);
	network.Update(60000U);
	zassert_equal(fake_wifi.connect_count, 1);
	zassert_false(network.IsAccessPoint());

	SetConnected(false);
	network.Update(1000U);
	zassert_equal(fake_wifi.connect_count, 2);
	zassert_equal(fake_wifi.access_point_count, 0);
}

ZTEST(network, test_2_open_network)
{
	zassert_true(Spindle::SetNetwork(preferences, "Open", ""));
	network.Start(preferences);
	network.Update(0U);
	zassert_equal(fake_wifi.connect_count, 1);
	zassert_equal(fake_wifi.security, WIFI_SECURITY_TYPE_NONE);
	zassert_str_equal(fake_wifi.psk, "");
}

ZTEST(network, test_3_access_point_if_the_network_is_not_there)
{
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	zassert_true(Spindle::SetPassword(preferences.myAccessPointPassword, "tungsten"));
	fake_wifi.is_refusing = true;
	network.Start(preferences);
	network.Update(0U);
	zassert_false(network.IsAccessPoint());
	network.Update(20000U);
	zassert_equal(fake_wifi.disconnect_count, 1, "stop trying");
	zassert_equal(fake_wifi.access_point_count, 1);
	zassert_str_equal(fake_wifi.ssid, "XP200-panel");
	zassert_str_equal(fake_wifi.psk, "tungsten");
	zassert_equal(fake_wifi.security, WIFI_SECURITY_TYPE_PSK);
	zassert_true(network.IsAccessPoint());

	net_in_addr address{};
	zassert_ok(net_addr_pton(NET_AF_INET, "192.168.4.1", &address));
	net_if *iface{nullptr};
	zassert_not_null(net_if_ipv4_addr_lookup(&address, &iface));
	const net_in_addr netmask{net_if_ipv4_get_netmask_by_addr(iface, &address)};
	std::array<char, NET_IPV4_ADDR_LEN> text{};
	zassert_str_equal(net_addr_ntop(NET_AF_INET, &netmask, text.data(), text.size()), "255.255.255.0");
}
