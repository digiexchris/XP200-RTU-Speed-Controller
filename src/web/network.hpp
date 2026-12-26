// SPDX-License-Identifier: MIT

#ifndef WEB_NETWORK_HPP
#define WEB_NETWORK_HPP

// Connects the panel to the user's Wi-Fi network, or makes one of its own. Without Wi-Fi,
// as on native_sim, this does nothing.

#include "service/networkplan.hpp"
#include "service/preferences.hpp"

#include <atomic>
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
		void Start(const Preferences &somePreferences);
		void Update(std::uint32_t anElapsedMs); // about once per second

		// From any thread.
		[[nodiscard]] bool IsAccessPoint() const;

	private:
		void Join();
		void StartAccessPoint();

		std::optional<NetworkPlan> myPlan{};
		Preferences myPreferences{};
		std::atomic<bool> myIsAccessPoint{false};
	};
}

#endif
