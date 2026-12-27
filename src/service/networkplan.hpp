// SPDX-License-Identifier: MIT

#ifndef SERVICE_NETWORKPLAN_HPP
#define SERVICE_NETWORKPLAN_HPP

// When to join the user's Wi-Fi network, and when to be an access point. No Zephyr and no
// hardware.

#include "service/networkstatus.hpp"

#include <cstdint>

namespace Spindle
{
	enum class NetworkAction : std::uint8_t
	{
		None,
		Search, // for networks in range, after leaving the one it is joining
		Join,	// after stopping its own
		StartAccessPoint
	};

	// Since the last time, except for the first one.
	struct NetworkEvents
	{
		bool myIsConnected{false}; // now
		bool myIsSearched{false};
		bool myIsInUse{false}; // someone joined the panel's own network, or uses the page
	};

	class NetworkPlan
	{
	public:
		// If the network can't be joined, something may be wrong with its settings, so the
		// access point makes it possible to change them.
		static constexpr std::uint32_t joinTimeMs{20000U};
		// Once it has worked, keep trying, without an access point.
		static constexpr std::uint32_t retryTimeMs{10000U};
		// Normally 2 or 3 seconds.
		static constexpr std::uint32_t searchTimeMs{10000U};
		// Try the user's network again if nobody has used the panel's own for so long.
		static constexpr std::uint32_t quietTimeMs{300000U};

		explicit NetworkPlan(bool aHasNetwork);

		// Call regularly. Returns what to do now.
		[[nodiscard]] NetworkAction Update(const NetworkEvents &someEvents, std::uint32_t anElapsedMs);
		[[nodiscard]] NetworkMode GetMode() const;

	private:
		enum class Step : std::uint8_t
		{
			Start,
			Searching,
			Joining,
			Joined,
			Lost,
			AccessPoint
		};

		[[nodiscard]] NetworkAction Search();
		[[nodiscard]] NetworkAction Join();
		[[nodiscard]] NetworkAction StartAccessPoint();

		std::uint32_t myTimeLeftMs{0U};
		Step myStep{Step::Start};
		bool myHasNetwork;
		bool myIsJoinNext; // after the search
	};
}

#endif
