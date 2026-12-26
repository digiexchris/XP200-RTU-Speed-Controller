// SPDX-License-Identifier: MIT

#ifndef SERVICE_NETWORKPLAN_HPP
#define SERVICE_NETWORKPLAN_HPP

// When to join the user's Wi-Fi network, and when to be an access point. No Zephyr and no
// hardware.

#include <cstdint>

namespace Spindle
{
	enum class NetworkAction : std::uint8_t
	{
		None,
		Join,
		StartAccessPoint
	};

	class NetworkPlan
	{
	public:
		// If the network can't be joined after power-up, something may be wrong with its
		// settings, so the access point makes it possible to change them.
		static constexpr std::uint32_t joinTimeMs{20000U};
		// Once it has worked, keep trying.
		static constexpr std::uint32_t retryTimeMs{10000U};

		explicit NetworkPlan(bool aHasNetwork);

		// Call regularly. Returns what to do now.
		[[nodiscard]] NetworkAction Update(bool anIsConnected, std::uint32_t anElapsedMs);
		[[nodiscard]] bool IsAccessPoint() const;

	private:
		enum class Step : std::uint8_t
		{
			Start,
			Joining,
			Joined,
			Lost,
			AccessPoint
		};

		std::uint32_t myTimeLeftMs{0U};
		Step myStep{Step::Start};
		bool myHasNetwork;
	};
}

#endif
