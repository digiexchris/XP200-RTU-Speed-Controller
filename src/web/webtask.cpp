// SPDX-License-Identifier: MIT

#include "web/webtask.hpp"

#include "web/logstore.hpp"
#include "web/preferencestore.hpp"
#include "web/webserver.hpp"

#include <zephyr/app_version.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/reboot.h>
#if defined(CONFIG_SHELL)
#include <zephyr/shell/shell.h>
#endif

#include <cerrno>

LOG_MODULE_REGISTER(web, LOG_LEVEL_INF);

// The page looks for this text in a new firmware, so that it can refuse one for another
// board.
#define PANEL_VERSION "spindle-panel " CONFIG_BOARD " " APP_VERSION_STRING

namespace Spindle
{
	namespace
	{
		constexpr std::int32_t priority{12}; // below the display
		constexpr std::int32_t passTimeMs{1000};
		constexpr std::int32_t replyTimeMs{500}; // enough for the reply to arrive

		WebTask *theTask{nullptr};
	}

	WebTask::WebTask(Port &aPort) noexcept
		: Host{}, myPort{&aPort}
	{
		static_cast<void>(k_mutex_init(&myLock));
		k_work_init_delayable(&myRestart, &RestartLater);
	}

	void WebTask::Start()
	{
		theTask = this;
		static_cast<void>(k_thread_create(&myThread, myStack, K_KERNEL_STACK_SIZEOF(myStack), &Run, this, nullptr, nullptr,
										  static_cast<int>(priority), 0U, K_NO_WAIT));
		static_cast<void>(k_thread_name_set(&myThread, "web"));
	}

	void WebTask::RestartLater(k_work *) noexcept { theTask->TryRestart(); }
	void WebTask::Run(void *aTask, void *, void *) noexcept { static_cast<WebTask *>(aTask)->Work(); }

	void WebTask::Work()
	{
		{
			// This may take long, the first time.
			const Lock lock{myLock};
			myPreferences = LoadPreferences();
			myLastGears = myPreferences.myGears;
		}
		myIsReady = true;
		// Before the network, because Wi-Fi may take long to start. The shown speeds depend on
		// the gears.
		while (!myPort->SetGears(myLastGears))
		{
			// The control thread isn't running yet.
			static_cast<void>(k_msleep(passTimeMs));
		}
		NetworkStatus status;
		status.myMode = NetworkMode::Starting;
		myPort->Publish(status);
		myNetwork.Start(GetPreferences());
		if (!StartWebServer(mySite))
		{
			LOG_ERR("The web server could not be started");
		}

		std::int64_t last{k_uptime_get()};
		while (true)
		{
			// k_uptime_delta also sets last to the time now.
			myNetwork.Update(myIsInUse.exchange(false), static_cast<std::uint32_t>(k_uptime_delta(&last)));
			myPort->Publish(myNetwork.GetStatus());
			Tend();
			static_cast<void>(k_msleep(passTimeMs));
		}
	}

	void WebTask::Tend()
	{
		// Someone may be pressing the gear buttons, so wait until the gear stays the same.
		const Gears gears{myPort->GetSnapshot().myGears};
		const bool isSteady{gears == myLastGears};
		myLastGears = gears;
		if (isSteady && IsIdle())
		{
			const Lock lock{myLock};
			if (!(gears == myPreferences.myGears))
			{
				myPreferences.myGears = gears;
				if (!StorePreferences(myPreferences))
				{
					LOG_ERR("The gears could not be stored");
				}
			}
		}
		if (myIsLoginNoted.load() && IsIdle())
		{
			myIsLoginNoted = false;
			Upgrade::Confirm();
		}
	}

	bool WebTask::IsIdle() { return Spindle::IsIdle(myPort->GetSnapshot().myView.myState); }

	bool WebTask::Reset()
	{
		if (!myIsReady.load() || !IsIdle())
		{
			return false;
		}
		const Preferences defaults{};
		const bool isStored{Store(defaults)};
		Restart();
		return isStored;
	}

	Backend &WebTask::GetBackend() { return *myPort; }
	bool WebTask::SetGears(const Gears &someGears) { return myPort->SetGears(someGears); }

	Preferences WebTask::GetPreferences()
	{
		const Lock lock{myLock};
		return myPreferences;
	}

	bool WebTask::Store(const Preferences &somePreferences)
	{
		const Lock lock{myLock};
		// The gears may have changed since.
		const Gears gears{myPreferences.myGears};
		myPreferences = somePreferences;
		myPreferences.myGears = gears;
		return StorePreferences(myPreferences);
	}

	void WebTask::WriteNetworks(Sink &aSink) { Network::WriteNetworks(aSink); }
	void WebTask::NoteUse() { myIsInUse = true; }
	std::uint32_t WebTask::ReadLog(std::uint32_t aPosition, Sink &aSink) { return Spindle::ReadLog(aPosition, aSink); }
	bool WebTask::WriteFirmware(std::uint32_t aPosition, std::string_view someBytes) { return myUpgrade.Write(aPosition, someBytes); }
	bool WebTask::FinishFirmware() { return myUpgrade.Finish(); }
	void WebTask::NoteLogin() { myIsLoginNoted = true; }

	void WebTask::Restart() { static_cast<void>(k_work_reschedule(&myRestart, K_MSEC(replyTimeMs))); }

	void WebTask::TryRestart()
	{
		if (IsIdle())
		{
			sys_reboot(SYS_REBOOT_COLD);
		}
		Restart();
	}

	std::uint64_t WebTask::MakeKey()
	{
		std::uint64_t key{0U};
		return (sys_csrand_get(&key, sizeof(key)) == 0) ? key : 0U;
	}

	std::uint32_t WebTask::GetTimeMs() { return k_uptime_get_32(); }
	std::string_view WebTask::GetVersion() { return PANEL_VERSION; }

#if defined(CONFIG_SHELL)
	namespace
	{
		int ResetFromShell(const shell *aShell, std::size_t, char **)
		{
			const bool isDone{(theTask != nullptr) ? theTask->Reset() : false};
			shell_print(aShell, "%s", isDone ? "Back to the default passwords and no Wi-Fi network. Restarting." : "Not now: stop the motor first.");
			return isDone ? 0 : -EBUSY;
		}
	}
#endif
}

#if defined(CONFIG_SHELL)
SHELL_STATIC_SUBCMD_SET_CREATE(webCommands,
							   SHELL_CMD_ARG(reset, NULL, "Default passwords and no Wi-Fi network, then restart", Spindle::ResetFromShell, 1, 0),
							   SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(web, &webCommands, "The web page", NULL);
#endif
