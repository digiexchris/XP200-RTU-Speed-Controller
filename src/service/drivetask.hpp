// SPDX-License-Identifier: MIT

#ifndef SERVICE_DRIVETASK_HPP
#define SERVICE_DRIVETASK_HPP

// Runs the drive in a thread of its own, so that nobody else waits for its replies. The
// threads share only the latest target and status.

#include "control/changes.hpp"
#include "control/drive.hpp"
#include "control/driveprotocol.hpp"
#include "machine/machine.hpp"
#include "service/port.hpp"

#include <zephyr/kernel.h>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace Spindle
{
	class DriveTask
	{
	public:
		// All three must exist for as long as the program runs.
		DriveTask(DriveProtocol &aProtocol, MessageBox &someMessages) noexcept;
		DriveTask(const DriveTask &) = delete;
		DriveTask(DriveTask &&) = delete;
		DriveTask &operator=(const DriveTask &) = delete;
		DriveTask &operator=(DriveTask &&) = delete;
		~DriveTask() = default;

		// Starts the thread, which disables the drive first of all.
		void Start();

		// For the control thread. These never wait.
		void SetTarget(const Target &aTarget);
		[[nodiscard]] DriveStatus GetStatus();
		// See Drive. The status takes these into account at once.
		void Synchronize(const Changes &someChanges);
		void AcceptRestart();

		// One pass of the thread. Waits for the drive's reply.
		void Step(std::uint32_t anElapsedMs);

	private:
		static constexpr std::size_t stackSize{4096U};

		static void Run(void *aTask, void *, void *) noexcept;
		[[noreturn]] void Work();
		[[nodiscard]] bool Open(std::uint32_t anElapsedMs);
		void TakeOrders();
		void Serve();
		void PublishStatus();

		K_KERNEL_STACK_MEMBER(myStack, stackSize);
		k_thread myThread{};
		k_spinlock myLock{}; // for what the threads share, which is the next five
		std::optional<Changes> myNewChanges{};
		std::optional<Target> myNewTarget{};
		DriveStatus myStatus;
		bool myIsRestartAccepted{false};

		Drive myDrive;
		DriveProtocol *myProtocol;
		MessageBox *myMessages;
		std::uint32_t myRetryTimeLeftMs{0U};
		bool myIsOpen{false};
		bool myIsFailureLogged{false};
	};
}

#endif
