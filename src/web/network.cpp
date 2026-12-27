// SPDX-License-Identifier: MIT

#include "web/network.hpp"

#include "service/mailbox.hpp"
#include "service/networklist.hpp"

#include <zephyr/kernel.h>

#if defined(CONFIG_NET_L2_WIFI_MGMT)
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/dhcpv4_server.h>
#include <zephyr/net/mdns_responder.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <iterator>
#include <string_view>

LOG_MODULE_REGISTER(network, LOG_LEVEL_INF);

#define WIFI_NODE DT_PHANDLE(DT_PATH(zephyr_user), wifi)
BUILD_ASSERT(DT_PROP(WIFI_NODE, zephyr_deferred_init) != 0, "Zephyr would start Wi-Fi before the control thread. "
															"Add zephyr,deferred-init to it in the overlay");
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
		std::atomic<bool> isSearched{false};
		std::atomic<bool> isSomeoneJoined{false}; // the panel's own network
		bool isListening{false};
		NetworkList foundNetworks{}; // so far
		NetworkList networks{};		 // of the last search that worked
		K_MUTEX_DEFINE(networksLock);
		net_mgmt_event_callback wifiEvents{};
		net_mgmt_event_callback addressEvents{};

		// Leaves out the ones that the panel can't join.
		void NoteFound(const wifi_scan_result &aResult)
		{
			const bool isOpen{aResult.security == WIFI_SECURITY_TYPE_NONE};
			if (isOpen || (aResult.security == WIFI_SECURITY_TYPE_PSK) || (aResult.security == WIFI_SECURITY_TYPE_WPA_AUTO_PERSONAL))
			{
				foundNetworks.Add(std::string_view{reinterpret_cast<const char *>(&aResult.ssid[0]), static_cast<std::size_t>(aResult.ssid_length)}, aResult.rssi, isOpen);
			}
		}

		void FinishSearch(bool anIsDone)
		{
			if (anIsDone)
			{
				const Lock lock{networksLock};
				networks = foundNetworks;
			}
			foundNetworks = NetworkList{};
			isSearched = true;
		}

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
			else if (anEvent == NET_EVENT_WIFI_SCAN_RESULT)
			{
				NoteFound(*static_cast<const wifi_scan_result *>(aCallback->info));
			}
			else if (anEvent == NET_EVENT_WIFI_SCAN_DONE)
			{
				FinishSearch(static_cast<const wifi_status *>(aCallback->info)->status == 0);
			}
			else if (anEvent == NET_EVENT_WIFI_AP_STA_CONNECTED)
			{
				isSomeoneJoined = true;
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

		// What Zephyr does at boot for the interface of a device that is ready by then.
		bool SetUpInterface(const device *aWifi)
		{
			net_if *const interface{net_if_lookup_by_dev(aWifi)};
			static_cast<void>(k_mutex_init(&interface->lock));
			static_cast<void>(k_mutex_init(&interface->tx_lock));
			net_if_flag_set(interface, NET_IF_IPV4);
			static_cast<const net_if_api *>(aWifi->api)->init(interface);
			const bool isUp{net_if_up(interface) == 0};
			// At boot, it left out this interface.
			return isUp && (mdns_responder_enable_iface(interface) == 0);
		}

		// Zephyr doesn't start Wi-Fi at boot, so that a chip that hangs can't keep the control
		// thread from starting.
		bool StartWifi()
		{
			const device *const wifi{DEVICE_DT_GET(WIFI_NODE)};
			return device_is_ready(wifi) || ((device_init(wifi) == 0) && SetUpInterface(wifi));
		}

		bool HasNetwork(const Preferences &somePreferences) { return !std::string_view{somePreferences.myNetwork.data()}.empty(); }

		void Listen()
		{
			if (!isListening)
			{
				isListening = true;
				net_mgmt_init_event_callback(&wifiEvents, &HandleWifi, NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT | NET_EVENT_WIFI_SCAN_RESULT |
																			   NET_EVENT_WIFI_SCAN_DONE | NET_EVENT_WIFI_AP_STA_CONNECTED);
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

		void StopAccessPoint(net_if *anInterface)
		{
			static_cast<void>(net_dhcpv4_server_stop(anInterface));
			static_cast<void>(net_mgmt(NET_REQUEST_WIFI_AP_DISABLE, anInterface, nullptr, 0U));
			net_in_addr address{};
			if ((net_addr_pton(addressFamily, Network::accessPointAddress, &address) != 0) || !net_if_ipv4_addr_rm(anInterface, &address))
			{
				LOG_WRN("The address of the panel's own network could not be removed");
			}
		}

		void CopyText(std::string_view aText, NetworkStatus &aStatus)
		{
			static_cast<void>(std::copy_n(aText.begin(), std::min(aText.size(), NetworkStatus::maxNameLength), aStatus.myName.begin()));
		}
	}

	void Network::Start(const Preferences &somePreferences)
	{
		isConnected = false;
		isSearched = false;
		isSomeoneJoined = false;
		myPreferences = somePreferences;
		myPlan.reset();
		const NetworkStatus nothing;
		myStatus = nothing;
		if (StartWifi())
		{
			Listen();
			static_cast<void>(myPlan.emplace(HasNetwork(myPreferences)));
		}
		else
		{
			LOG_ERR("Wi-Fi doesn't start, so there is no web page. Everything else works without it");
		}
	}

	void Network::Update(bool anIsInUse, std::uint32_t anElapsedMs)
	{
		if (myPlan.has_value())
		{
			NetworkEvents events;
			events.myIsConnected = isConnected.load();
			events.myIsSearched = isSearched.exchange(false);
			events.myIsInUse = isSomeoneJoined.exchange(false) || anIsInUse;
			switch (myPlan->Update(events, anElapsedMs))
			{
			case NetworkAction::Search:
				Search();
				break;
			case NetworkAction::Join:
				Join();
				break;
			case NetworkAction::StartAccessPoint:
				StartAccessPoint();
				break;
			case NetworkAction::None:
				break;
			}
			UpdateStatus();
		}
	}

	void Network::Search()
	{
		net_if *const interface{net_if_get_first_wifi()};
		// This is still what it did before.
		if (myStatus.myMode == NetworkMode::Joining)
		{
			static_cast<void>(net_mgmt(NET_REQUEST_WIFI_DISCONNECT, interface, nullptr, 0U));
			net_dhcpv4_stop(interface);
		}
		if (net_mgmt(NET_REQUEST_WIFI_SCAN, interface, nullptr, 0U) != 0)
		{
			LOG_WRN("Wi-Fi refused to look for networks");
			isSearched = true;
		}
	}

	void Network::Join()
	{
		if (myStatus.myMode == NetworkMode::AccessPoint)
		{
			StopAccessPoint(net_if_get_first_wifi());
		}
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

	void Network::UpdateStatus()
	{
		NetworkStatus status;
		status.myMode = myPlan->GetMode();
		if (status.myMode == NetworkMode::AccessPoint)
		{
			CopyText(accessPointName, status);
		}
		else if (status.myMode != NetworkMode::Starting)
		{
			CopyText(myPreferences.myNetwork.data(), status);
		}
		else
		{
			// It hasn't chosen one yet.
		}
		const net_in_addr *const address{net_if_ipv4_get_global_addr(net_if_get_first_wifi(), NET_ADDR_PREFERRED)};
		if ((address != nullptr) && ((status.myMode == NetworkMode::AccessPoint) || (status.myMode == NetworkMode::Joined)))
		{
			static_cast<void>(std::copy(std::begin(address->s4_addr), std::end(address->s4_addr), status.myAddress.begin()));
		}
		myStatus = status;
	}

	void Network::WriteNetworks(Sink &aSink)
	{
		const Lock lock{networksLock};
		networks.Write(aSink);
	}
#else
	void Network::Start(const Preferences &) {}
	void Network::Update(bool, std::uint32_t) {}
	void Network::Search() {}
	void Network::UpdateStatus() {}
	void Network::Join() {}
	void Network::StartAccessPoint() {}
	void Network::WriteNetworks(Sink &) {}
#endif

	NetworkStatus Network::GetStatus() const { return myStatus; }
}
