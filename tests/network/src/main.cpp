// SPDX-License-Identifier: MIT

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/ztest.h>

#include "../../service/src/fakebackend.hpp"
#include "fakewifi.h"
#include "web/network.hpp"

#include <array>
#include <cerrno>
#include <string>

using Spindle::Network;
using Spindle::NetworkMode;
using Spindle::Preferences;

namespace
{
	const device *const wifi{DEVICE_DT_GET(DT_NODELABEL(fakewifi))};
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

	void FinishSearch(int aStatus = 0)
	{
		fake_wifi_finish_search(aStatus);
		k_msleep(50);
	}

	void Update(std::uint32_t anElapsedMs, bool anIsInUse = false) { network.Update(anIsInUse, anElapsedMs); }

	NetworkMode GetMode() { return network.GetStatus().myMode; }

	std::string ShowNetworks()
	{
		Text text{};
		network.WriteNetworks(text);
		return text.myText;
	}

	bool HasPanelAddress()
	{
		net_in_addr address{};
		zassert_ok(net_addr_pton(NET_AF_INET, "192.168.4.1", &address));
		net_if *iface{nullptr};
		return net_if_ipv4_addr_lookup(&address, &iface) != nullptr;
	}
}

ZTEST_SUITE(network, nullptr, nullptr, Before, nullptr, nullptr);

// In this order: the access point stays on.

// A chip that hangs while it starts must not keep the control thread from starting.
ZTEST(network, test_0_wifi_is_not_started_at_boot)
{
	zassert_false(device_is_ready(wifi));
}

ZTEST(network, test_0_works_without_wifi)
{
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	fake_wifi.init_result = -EIO;
	network.Start(preferences);
	Update(0U);
	Update(20000U);
	zassert_equal(fake_wifi.init_count, 1);
	zassert_equal(fake_wifi.search_count, 0);
	zassert_equal(fake_wifi.connect_count, 0);
	zassert_equal(fake_wifi.disconnect_count, 0);
	zassert_equal(fake_wifi.access_point_count, 0);
	zassert_equal(GetMode(), NetworkMode::None);
}

ZTEST(network, test_1_joins_the_users_network)
{
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	network.Start(preferences);
	zassert_equal(fake_wifi.init_count, 1);
	zassert_true(device_is_ready(wifi));
	Update(0U);
	zassert_equal(fake_wifi.search_count, 1);
	zassert_equal(fake_wifi.connect_count, 0, "not while it searches");
	zassert_equal(fake_wifi.disconnect_count, 0);
	zassert_equal(GetMode(), NetworkMode::Starting);
	FinishSearch();
	Update(1000U);
	zassert_equal(fake_wifi.connect_count, 1);
	zassert_str_equal(fake_wifi.ssid, "Shop");
	zassert_str_equal(fake_wifi.psk, "carbide insert");
	zassert_equal(fake_wifi.security, WIFI_SECURITY_TYPE_PSK);
	zassert_equal(GetMode(), NetworkMode::Joining);
	zassert_str_equal(network.GetStatus().myName.data(), "Shop");

	SetConnected(true);
	Update(1000U);
	Update(60000U);
	zassert_equal(fake_wifi.connect_count, 1);
	zassert_equal(GetMode(), NetworkMode::Joined);
	zassert_false(Spindle::HasAddress(network.GetStatus()), "nobody gave it one yet");
	net_in_addr address{};
	zassert_ok(net_addr_pton(NET_AF_INET, "10.0.0.12", &address));
	net_if *const interface{net_if_lookup_by_dev(wifi)};
	zassert_not_null(net_if_ipv4_addr_add(interface, &address, NET_ADDR_MANUAL, 0U));
	Update(1000U);
	const Spindle::NetworkStatus::Address expected{10U, 0U, 0U, 12U};
	zassert_true(network.GetStatus().myAddress == expected);

	SetConnected(false);
	Update(1000U);
	zassert_equal(fake_wifi.connect_count, 2);
	zassert_equal(fake_wifi.access_point_count, 0);
	zassert_false(Spindle::HasAddress(network.GetStatus()));
	zassert_true(net_if_ipv4_addr_rm(interface, &address));
}

// Zephyr sets this up at boot, but not for a chip that starts later.
ZTEST(network, test_2_interface_is_ready_for_use)
{
	net_if *const interface{net_if_lookup_by_dev(wifi)};
	zassert_true(net_if_is_admin_up(interface));
	zassert_true(net_if_flag_is_set(interface, NET_IF_IPV4));
	zassert_equal(net_if_get_link_addr(interface)->len, 6U);
	zassert_equal(net_if_get_first_wifi(), interface);
}

// So that http://xp200.local works.
ZTEST(network, test_2_listens_for_its_name)
{
	net_in_addr group{};
	zassert_ok(net_addr_pton(NET_AF_INET, "224.0.0.251", &group));
	net_if *interface{net_if_lookup_by_dev(wifi)};
	zassert_not_null(net_if_ipv4_maddr_lookup(&group, &interface));
}

ZTEST(network, test_2_open_network)
{
	zassert_true(Spindle::SetNetwork(preferences, "Open", ""));
	network.Start(preferences);
	zassert_equal(fake_wifi.init_count, 0, "only started once");
	Update(0U);
	FinishSearch();
	Update(1000U);
	zassert_equal(fake_wifi.connect_count, 1);
	zassert_equal(fake_wifi.security, WIFI_SECURITY_TYPE_NONE);
	zassert_str_equal(fake_wifi.psk, "");
}

ZTEST(network, test_2_networks_in_range)
{
	network.Start(preferences);
	Update(0U);
	fake_wifi_find("Shop", -60, WIFI_SECURITY_TYPE_PSK);
	k_msleep(50);
	zassert_str_equal(ShowNetworks().c_str(), "", "not half of them");
	fake_wifi_find("Cafe", -70, WIFI_SECURITY_TYPE_NONE);
	k_msleep(50);
	fake_wifi_find("New", -50, WIFI_SECURITY_TYPE_WPA_AUTO_PERSONAL);
	k_msleep(50);
	fake_wifi_find("Company", -40, WIFI_SECURITY_TYPE_EAP); // the panel can't join it
	k_msleep(50);
	FinishSearch();
	zassert_str_equal(ShowNetworks().c_str(), "-50,secured,New\n-60,secured,Shop\n-70,open,Cafe\n");

	network.Start(preferences);
	Update(0U);
	zassert_not_equal(ShowNetworks().size(), 0U, "the old ones until there are new ones");
	fake_wifi_find("Other", -60, WIFI_SECURITY_TYPE_PSK);
	k_msleep(50);
	FinishSearch(-EIO);
	zassert_not_equal(ShowNetworks().find("Shop"), std::string::npos, "it failed");

	network.Start(preferences);
	Update(0U);
	fake_wifi_find("Office", -60, WIFI_SECURITY_TYPE_PSK);
	k_msleep(50);
	FinishSearch();
	zassert_str_equal(ShowNetworks().c_str(), "-60,secured,Office\n");
}

ZTEST(network, test_2_joins_even_if_it_cannot_search)
{
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	fake_wifi.search_result = -EIO;
	network.Start(preferences);
	Update(0U);
	Update(1000U);
	zassert_equal(fake_wifi.search_count, 1);
	zassert_equal(fake_wifi.connect_count, 1);
}

ZTEST(network, test_3_access_point_if_the_network_is_not_there)
{
	zassert_true(Spindle::SetNetwork(preferences, "Shop", "carbide insert"));
	zassert_true(Spindle::SetPassword(preferences.myAccessPointPassword, "tungsten"));
	fake_wifi.is_refusing = true;
	network.Start(preferences);
	Update(0U);
	FinishSearch();
	Update(1000U);
	zassert_equal(fake_wifi.connect_count, 1);
	Update(20000U);
	zassert_equal(fake_wifi.disconnect_count, 1, "stop trying");
	zassert_equal(fake_wifi.search_count, 2);
	zassert_equal(fake_wifi.access_point_count, 0);
	FinishSearch();
	Update(1000U);
	zassert_equal(fake_wifi.access_point_count, 1);
	zassert_str_equal(fake_wifi.ssid, "XP200-panel");
	zassert_str_equal(fake_wifi.psk, "tungsten");
	zassert_equal(fake_wifi.security, WIFI_SECURITY_TYPE_PSK);
	zassert_equal(GetMode(), NetworkMode::AccessPoint);
	zassert_str_equal(network.GetStatus().myName.data(), "XP200-panel");

	net_in_addr address{};
	zassert_ok(net_addr_pton(NET_AF_INET, "192.168.4.1", &address));
	net_if *iface{nullptr};
	zassert_not_null(net_if_ipv4_addr_lookup(&address, &iface));
	const net_in_addr netmask{net_if_ipv4_get_netmask_by_addr(iface, &address)};
	std::array<char, NET_IPV4_ADDR_LEN> text{};
	zassert_str_equal(net_addr_ntop(NET_AF_INET, &netmask, text.data(), text.size()), "255.255.255.0");
	k_msleep(1000);
	Update(1000U);
	const Spindle::NetworkStatus::Address expected{192U, 168U, 4U, 1U};
	zassert_true(network.GetStatus().myAddress == expected);
}

ZTEST(network, test_4_someone_on_its_own_network_keeps_it_there)
{
	Update(290000U);
	fake_wifi_let_someone_join();
	k_msleep(50);
	Update(1000U);
	Update(290000U);
	Update(1000U, true);
	Update(290000U);
	zassert_equal(fake_wifi.access_point_stop_count, 0);
	zassert_equal(fake_wifi.connect_count, 0);
	zassert_equal(GetMode(), NetworkMode::AccessPoint);
}

ZTEST(network, test_5_tries_the_users_network_again_later)
{
	Update(300000U);
	zassert_equal(fake_wifi.access_point_stop_count, 1);
	zassert_equal(fake_wifi.connect_count, 1);
	zassert_str_equal(fake_wifi.ssid, "Shop");
	zassert_false(HasPanelAddress());

	// Still not there, so its own network must work a second time.
	Update(20000U);
	FinishSearch();
	Update(1000U);
	zassert_equal(fake_wifi.access_point_count, 1);
	zassert_true(HasPanelAddress());
	zassert_equal(GetMode(), NetworkMode::AccessPoint);

	Update(300000U);
	SetConnected(true);
	Update(1000U);
	zassert_equal(GetMode(), NetworkMode::Joined);
	zassert_equal(fake_wifi.access_point_stop_count, 2);
}
