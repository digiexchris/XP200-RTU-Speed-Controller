// SPDX-License-Identifier: MIT

#ifndef WEB_WEBTASK_HPP
#define WEB_WEBTASK_HPP

// Runs the web interface, from threads with a lower priority than the control thread and
// the display.

#include "service/port.hpp"
#include "service/preferences.hpp"
#include "service/site.hpp"
#include "web/network.hpp"
#include "web/upgrade.hpp"

#include <zephyr/kernel.h>

#include <atomic>
#include <cstdint>

namespace Spindle
{
	class WebTask final : public Host
	{
	public:
		// The port and the task must exist for as long as the program runs.
		explicit WebTask(Port &aPort) noexcept;

		void Start();

		// Back to the default passwords and no network, then restarts. The gears stay. For
		// who has forgotten a password. Returns false while the motor is in use.
		[[nodiscard]] bool Reset();

		// From the web server's thread.
		[[nodiscard]] Backend &GetBackend() override;
		[[nodiscard]] bool SetGears(const Gears &someGears) override;
		[[nodiscard]] Preferences GetPreferences() override;
		[[nodiscard]] bool Store(const Preferences &somePreferences) override;
		void WriteNetworks(Sink &aSink) override;
		void NoteUse() override;
		[[nodiscard]] std::uint32_t ReadLog(std::uint32_t aPosition, Sink &aSink) override;
		[[nodiscard]] bool WriteFirmware(std::uint32_t aPosition, std::string_view someBytes) override;
		[[nodiscard]] bool FinishFirmware() override;
		void NoteLogin() override;
		void Restart() override;
		[[nodiscard]] std::uint64_t MakeKey() override;
		[[nodiscard]] std::uint32_t GetTimeMs() override;
		[[nodiscard]] std::string_view GetVersion() override;

	private:
		static constexpr std::size_t stackSize{8192U}; // also starts Wi-Fi

		static void Run(void *aTask, void *, void *) noexcept;
		static void RestartLater(k_work *) noexcept;
		[[noreturn]] void Work();
		void Tend();
		[[nodiscard]] bool IsIdle();
		void TryRestart();

		K_KERNEL_STACK_MEMBER(myStack, stackSize);
		k_thread myThread{};
		k_mutex myLock{}; // for the preferences
		k_work_delayable myRestart{};
		Preferences myPreferences{};
		Gears myLastGears;
		Network myNetwork{};
		Upgrade myUpgrade{};
		Site mySite{*this};
		Port *myPort;
		std::atomic<bool> myIsReady{false};
		std::atomic<bool> myIsLoginNoted{false};
		std::atomic<bool> myIsInUse{false}; // since the last pass
	};
}

#endif
