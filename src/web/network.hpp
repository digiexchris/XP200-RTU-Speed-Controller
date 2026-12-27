// SPDX-License-Identifier: MIT

#ifndef WEB_NETWORK_HPP
#define WEB_NETWORK_HPP

// Connects the panel to the user's Wi-Fi network, or makes one of its own. Without Wi-Fi,
// as on native_sim, this does nothing.

#include "service/networkplan.hpp"
#include "service/networkstatus.hpp"
#include "service/preferences.hpp"
#include "service/sink.hpp"

#include <cstdint>
#include <optional>

namespace Spindle
{
	class Network
	{
	public:
		static constexpr const char *accessPointName{"XP200-panel"};
		static constexpr const char *accessPointAddress{"192.168.4.1"};

		// The network must exist for as long as the program runs. Call these from one thread.
		// Start also starts the Wi-Fi chip, which may take long.
		void Start(const Preferences &somePreferences);
		// About once per second. While someone uses the page, the panel's own network stays.
		void Update(bool anIsInUse, std::uint32_t anElapsedMs);
		[[nodiscard]] NetworkStatus GetStatus() const;

		// The ones in range when it last searched. From any thread.
		static void WriteNetworks(Sink &aSink);

	private:
		void Search();
		void Join();
		void StartAccessPoint();
		void UpdateStatus();

		std::optional<NetworkPlan> myPlan{};
		Preferences myPreferences{};
		NetworkStatus myStatus;
	};
}

#endif
