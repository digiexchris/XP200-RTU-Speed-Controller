// SPDX-License-Identifier: MIT

#include "display/displaytask.hpp"
#include "modbus/modbusprotocol.hpp"
#include "panel/gpiopanel.hpp"
#include "service/drivetask.hpp"
#include "service/flashstore.hpp"
#include "service/port.hpp"
#include "service/station.hpp"
#if defined(CONFIG_SHELL)
#include "service/console.hpp"
#endif
#if defined(CONFIG_PANEL_WEB)
#include "web/webtask.hpp"
#endif

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(panel, LOG_LEVEL_INF);

namespace
{
	constexpr std::int32_t passTimeMs{10};

	Spindle::DisplayTask displayTask{DEVICE_DT_GET(DT_PHANDLE(DT_PATH(zephyr_user), display))};
	Spindle::Port port{};
	Spindle::ModbusProtocol protocol{DEVICE_DT_NAME(DT_CHOSEN(zephyr_modbus_serial))};
	Spindle::DriveTask driveTask{protocol, port.GetMessages()};
	Spindle::FlashStore changeStore{};
#if defined(CONFIG_PANEL_WEB)
	Spindle::WebTask webTask{port};
#endif
}

// The control thread. It reads the panel and decides what the drive should do. The drive's
// thread makes the drive do it, and is the only one that uses Modbus.
int main()
{
	// First of all, because this disables the drive.
	driveTask.Start();
	displayTask.Start();

	Spindle::GpioPanel gpioPanel{};
	if (!gpioPanel.Init())
	{
		LOG_ERR("The panel can't be used, so the e-stop counts as pressed");
	}

	const Spindle::Gears noGears;
	// Large, so not on the stack.
	static Spindle::Station station{driveTask, port, changeStore, noGears, Spindle::GpioPanel::GetCountsPerStep()};
#if defined(CONFIG_SHELL)
	Spindle::StartConsole(port);
#endif
#if defined(CONFIG_PANEL_WEB)
	webTask.Start();
#endif

	Spindle::State state{Spindle::State::Interlocked};
	std::int64_t last{k_uptime_get()};

	while (true)
	{
#if defined(CONFIG_SHELL)
		if (Spindle::IsConsoleActive())
		{
			port.NoteConsole();
		}
#endif
		// k_uptime_delta also sets last to the time now.
		const std::uint32_t elapsedMs{static_cast<std::uint32_t>(k_uptime_delta(&last))};
		const Spindle::View view{station.Step(gpioPanel.Read(), elapsedMs)};
		displayTask.Publish(view);

		if (view.myState != state)
		{
			state = view.myState;
			LOG_INF("%s", Spindle::GetName(state).data());
		}
		static_cast<void>(k_msleep(passTimeMs));
	}
}
