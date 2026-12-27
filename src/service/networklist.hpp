// SPDX-License-Identifier: MIT

#ifndef SERVICE_NETWORKLIST_HPP
#define SERVICE_NETWORKLIST_HPP

// The Wi-Fi networks in range, the strongest first. No Zephyr and no hardware.

#include "service/networkstatus.hpp"
#include "service/sink.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace Spindle
{
	class NetworkList
	{
	public:
		static constexpr std::size_t maxCount{16U};

		// The signal is in dBm. Hidden networks have no name and are left out, and so are the
		// weakest ones if there are too many. Several access points can have the same name.
		void Add(std::string_view aName, std::int8_t aSignal, bool anIsOpen);

		// A line for each: "SIGNAL,open,NAME" or "SIGNAL,secured,NAME".
		void Write(Sink &aSink) const;

	private:
		struct Item
		{
			std::array<char, NetworkStatus::maxNameLength + 1U> myName{};
			std::int8_t mySignal{0};
			bool myIsOpen{false};
		};

		std::array<Item, maxCount> myItems{};
		std::size_t myCount{0U};
	};
}

#endif
