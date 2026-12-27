// SPDX-License-Identifier: MIT

#ifndef SERVICE_NETWORKSTATUS_HPP
#define SERVICE_NETWORKSTATUS_HPP

// What there is to see of the panel's Wi-Fi. No Zephyr and no hardware.

#include "service/sink.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace Spindle
{
	enum class NetworkMode : std::uint8_t
	{
		None, // no Wi-Fi in this firmware, or it doesn't work
		Starting, // or looking for networks
		Joining,
		Joined,
		AccessPoint
	};

	struct NetworkStatus
	{
		static constexpr std::size_t maxNameLength{32U};

		using Address = std::array<std::uint8_t, 4U>;

		std::array<char, maxNameLength + 1U> myName{}; // ends in a 0
		Address myAddress{};						   // all 0 if there is none yet
		NetworkMode myMode{NetworkMode::None};
	};

	[[nodiscard]] bool operator==(const NetworkStatus &aStatus, const NetworkStatus &anOther);
	[[nodiscard]] bool HasAddress(const NetworkStatus &aStatus);

	// Such as 192.168.4.1. Nothing if there is none.
	void WriteAddress(Sink &aSink, const NetworkStatus &aStatus);
}

#endif
