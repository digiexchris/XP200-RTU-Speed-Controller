// SPDX-License-Identifier: MIT

#include "../../../common/fakeprotocol.hpp"
#include "service/drivetask.hpp"
#include "service/flashstore.hpp"
#include "service/port.hpp"
#include "service/station.hpp"
#include "web/webtask.hpp"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <array>
#include <utility>

LOG_MODULE_REGISTER(page_app, LOG_LEVEL_INF);

namespace
{
	// It refuses to read Pr040 and to write Pr071. Once it has stored 100 in Pr070, it has an
	// alarm. After Pr038 has changed, someone switches it off and on.
	FakeProtocol protocol{};
	std::int64_t restartTimeMs{0};

	void Live()
	{
		static bool isAlarmRaised{false};
		static std::int16_t filter{protocol.myStored[38]};
		if ((protocol.myStored[70] == 100) && !isAlarmRaised)
		{
			isAlarmRaised = true;
			protocol.myAlarmCode = 29U;
		}
		if (protocol.myStored[38] != filter)
		{
			filter = protocol.myStored[38];
			restartTimeMs = k_uptime_get() + 9000;
		}
		if ((restartTimeMs != 0) && (k_uptime_get() > restartTimeMs))
		{
			restartTimeMs = 0;
			protocol.Restart();
			LOG_INF("The drive starts");
		}
	}

	Spindle::Port port{};
	Spindle::DriveTask drive{protocol, port.GetMessages()};
	Spindle::FlashStore store{};
	Spindle::WebTask webTask{port};
}

int main()
{
	for (const auto &[number, value] : std::array<std::pair<std::size_t, std::int16_t>, 17U>{{{0, 315}, {2, 27}, {3, 105}, {4, 1}, {5, 50}, {6, 20}, {25, 1}, {66, -300}, {75, 3000}, {100, -15}, {101, 2}, {102, 3}, {153, 50}, {160, 10}, {181, 1}, {182, 2}, {183, 1}}})
	{
		protocol.myParameters[number] = value;
	}
	protocol.myStored = protocol.myParameters;
	protocol.myMissingParameter = 40U;
	protocol.myRefusedParameter = 71U;
	protocol.myHook = Live;
	drive.Start();

	static Spindle::Station station{drive, port, store, Spindle::Gears{}, 1U};
	Spindle::Pins pins{};
	pins.myIsEStopOpen = false;
	webTask.Start();
	std::int64_t last{k_uptime_get()};
	while (true)
	{
		static_cast<void>(station.Step(pins, static_cast<std::uint32_t>(k_uptime_delta(&last))));
		pins.myEncoderCount = 10; // 10%
		k_msleep(10);
	}
}
