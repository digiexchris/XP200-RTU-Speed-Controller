// SPDX-License-Identifier: MIT

#include "web/network.hpp"

#include <zephyr/kernel.h>

#if defined(CONFIG_NET_L2_WIFI_MGMT)
#include <zephyr/logging/log.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/dhcpv4_server.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>

#include <array>
#include <string_view>

LOG_MODULE_REGISTER(network, LOG_LEVEL_INF);
#endif

namespace Spindle
{
#if defined(CONFIG_NET_L2_WIFI_MGMT)
	namespace
	{
		constexpr const char *netmaskText{"255.255.255.0"};
		constexpr const char *firstClientText{"192.168.4.10"};
		constexpr net_sa_family_t addressFamily{static_cast<net_sa_family_t>(NET_AF_INET)};

		std::atomic<bool> isConnected{false};
		bool isListening{false};
		net_mgmt_event_callback wifiEvents{};
		net_mgmt_event_callback addressEvents{};

		void HandleWifi(net_mgmt_event_callback *aCallback, std::uint64_t anEvent, net_if *anInterface) noexcept
		{
			if (anEvent == NET_EVENT_WIFI_CONNECT_RESULT)
			{
				const wifi_status *const status{static_cast<const wifi_status *>(aCallback->info)};
				isConnected = (status->status == 0);
				if (isConnected.load())
				{
					LOG_INF("Joined the network");
					net_dhcpv4_start(anInterface);
				}
				else
				{
					LOG_WRN("Could not join the network (%d)", status->status);
				}
			}
			else if (anEvent == NET_EVENT_WIFI_DISCONNECT_RESULT)
			{
				isConnected = false;
				LOG_WRN("Lost the network");
			}
			else
			{
				// Not asked for.
			}
		}

		void HandleAddress(net_mgmt_event_callback *, std::uint64_t, net_if *anInterface) noexcept
		{
			std::array<char, NET_IPV4_ADDR_LEN> text{};
			const net_in_addr *const address{net_if_ipv4_get_global_addr(anInterface, NET_ADDR_PREFERRED)};
			if (address != nullptr)
			{
				LOG_INF("The web page is at http://%s", net_addr_ntop(addressFamily, address, text.data(), text.size()));
			}
		}

		bool HasNetwork(const Preferences &somePreferences) { return !std::string_view{somePreferences.myNetwork.data()}.empty(); }

		void Listen()
		{
			if (!isListening)
			{
				isListening = true;
				net_mgmt_init_event_callback(&wifiEvents, &HandleWifi, NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT);
				net_mgmt_add_event_callback(&wifiEvents);
				net_mgmt_init_event_callback(&addressEvents, &HandleAddress, NET_EVENT_IPV4_DHCP_BOUND);
				net_mgmt_add_event_callback(&addressEvents);
			}
		}

		// The texts must exist until the request has been made.
		wifi_connect_req_params MakeRequest(std::string_view aName, std::string_view aPassword)
		{
			wifi_connect_req_params request{};
			request.ssid = reinterpret_cast<const std::uint8_t *>(aName.data());
			request.ssid_length = static_cast<std::uint8_t>(aName.size());
			request.psk = reinterpret_cast<const std::uint8_t *>(aPassword.data());
			request.psk_length = static_cast<std::uint8_t>(aPassword.size());
			request.security = aPassword.empty() ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK;
			request.channel = WIFI_CHANNEL_ANY;
			request.band = WIFI_FREQ_BAND_2_4_GHZ;
			request.mfp = WIFI_MFP_OPTIONAL;
			request.timeout = SYS_FOREVER_MS;
			return request;
		}

		bool SetAddress(net_if *anInterface)
		{
			net_in_addr address{};
			net_in_addr netmask{};
			net_in_addr firstClient{};
			const bool isParsed{(net_addr_pton(addressFamily, Network::accessPointAddress, &address) == 0) &&
								(net_addr_pton(addressFamily, netmaskText, &netmask) == 0) &&
								(net_addr_pton(addressFamily, firstClientText, &firstClient) == 0)};
			return isParsed && (net_if_ipv4_addr_add(anInterface, &address, NET_ADDR_MANUAL, 0U) != nullptr) &&
				   net_if_ipv4_set_netmask_by_addr(anInterface, &address, &netmask) && (net_dhcpv4_server_start(anInterface, &firstClient) == 0);
		}
	}

	void Network::Start(const Preferences &somePreferences)
	{
		Listen();
		isConnected = false;
		myPreferences = somePreferences;
		static_cast<void>(myPlan.emplace(HasNetwork(myPreferences)));
		myIsAccessPoint = false;
	}

	void Network::Update(std::uint32_t anElapsedMs)
	{
		if (myPlan.has_value())
		{
			switch (myPlan->Update(isConnected.load(), anElapsedMs))
			{
			case NetworkAction::Join:
				Join();
				break;
			case NetworkAction::StartAccessPoint:
				StartAccessPoint();
				break;
			case NetworkAction::None:
				break;
			}
			myIsAccessPoint = myPlan->IsAccessPoint();
		}
	}

	void Network::Join()
	{
		wifi_connect_req_params request{MakeRequest(myPreferences.myNetwork.data(), myPreferences.myNetworkPassword.data())};
		LOG_INF("Joining %s", myPreferences.myNetwork.data());
		if (net_mgmt(NET_REQUEST_WIFI_CONNECT, net_if_get_first_wifi(), &request, sizeof(request)) != 0)
		{
			LOG_WRN("Wi-Fi refused to join");
		}
	}

	void Network::StartAccessPoint()
	{
		net_if *const interface{net_if_get_first_wifi()};
		if (HasNetwork(myPreferences))
		{
			static_cast<void>(net_mgmt(NET_REQUEST_WIFI_DISCONNECT, interface, nullptr, 0U));
			net_dhcpv4_stop(interface);
		}
		wifi_connect_req_params request{MakeRequest(accessPointName, myPreferences.myAccessPointPassword.data())};
		const bool isStarted{(net_mgmt(NET_REQUEST_WIFI_AP_ENABLE, interface, &request, sizeof(request)) == 0) && SetAddress(interface)};
		if (isStarted)
		{
			LOG_INF("Join the Wi-Fi network %s, then open http://%s", accessPointName, accessPointAddress);
		}
		else
		{
			LOG_ERR("The access point could not be started");
		}
	}
#else
	void Network::Start(const Preferences &) {}
	void Network::Update(std::uint32_t) {}
	void Network::Join() {}
	void Network::StartAccessPoint() {}
#endif

	bool Network::IsAccessPoint() const { return myIsAccessPoint.load(); }
}
