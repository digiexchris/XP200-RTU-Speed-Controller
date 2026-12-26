// SPDX-License-Identifier: MIT

#ifndef SERVICE_STATION_HPP
#define SERVICE_STATION_HPP

// The control loop: from the pins to what the drive should do, and what there is to see of
// it. It never waits for the drive.

#include "display/screen.hpp"
#include "machine/machine.hpp"
#include "panel/panel.hpp"
#include "service/changestore.hpp"
#include "service/drivetask.hpp"
#include "service/gears.hpp"
#include "service/port.hpp"

#include <array>
#include <cstdint>

namespace Spindle
{
	class Station
	{
	public:
		static constexpr std::uint32_t noticeTimeMs{2000U};

		// The task, port and store must outlive the station. If the last change of the
		// drive's parameters wasn't finished, this starts it again.
		Station(DriveTask &aDrive, Port &aPort, ChangeStore &aStore, const Gears &someGears, std::uint8_t aCountsPerStep) noexcept;

		// One pass. Returns what to display.
		[[nodiscard]] View Step(const Pins &somePins, std::uint32_t anElapsedMs);

	private:
		// Returns true if someone set other gears.
		[[nodiscard]] bool TakeRequest();
		[[nodiscard]] bool Obey(Order anOrder, std::int16_t aValue);
		[[nodiscard]] bool Save(const Changes &someChanges);
		void UpdateRecord(const DriveStatus &aStatus);
		void Keep(const Changes &someChanges);
		void UpdateNotice(bool anIsGearChanged, std::uint32_t anElapsedMs);

		DriveTask *myDrive;
		Port *myPort;
		ChangeStore *myStore;
		Changes myRecord; // what the store has
		Machine myMachine;
		Panel myPanel;
		Gears myGears;
		std::uint32_t myNoticeTimeLeftMs{0U};
		std::uint32_t myLongestPassMs{0U};
		std::array<char, View::maxNoticeLength + 1U> myNotice{};
		GearButtons myGearButtons{};
	};
}

#endif
