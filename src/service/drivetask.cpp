// SPDX-License-Identifier: MIT

#include "service/drivetask.hpp"

#include "control/permit.hpp"
#include "machine/countdown.hpp"

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(drive, LOG_LEVEL_INF);

namespace Spindle
{
	namespace
	{
		constexpr std::int32_t priority{2}; // above the control thread, but it mostly waits
		constexpr std::int32_t passTimeMs{5};
		constexpr std::uint32_t retryTimeMs{1000U};
	}

	DriveTask::DriveTask(DriveProtocol &aProtocol, MessageBox &someMessages) noexcept
		: myDrive{aProtocol}, myProtocol{&aProtocol}, myMessages{&someMessages}
	{
	}

	void DriveTask::Start()
	{
		static_cast<void>(k_thread_create(&myThread, myStack, K_KERNEL_STACK_SIZEOF(myStack), &Run, this, nullptr, nullptr,
										  static_cast<int>(priority), 0U, K_NO_WAIT));
		static_cast<void>(k_thread_name_set(&myThread, "drive"));
	}

	void DriveTask::Run(void *aTask, void *, void *) noexcept { static_cast<DriveTask *>(aTask)->Work(); }

	void DriveTask::Work()
	{
		std::int64_t last{k_uptime_get()};
		while (true)
		{
			// k_uptime_delta also sets last to the time now.
			Step(static_cast<std::uint32_t>(k_uptime_delta(&last)));
			static_cast<void>(k_msleep(passTimeMs));
		}
	}

	void DriveTask::SetTarget(const Target &aTarget)
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		myNewTarget = aTarget;
		k_spin_unlock(&myLock, key);
	}

	DriveStatus DriveTask::GetStatus()
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		DriveStatus status{myStatus};
		if (myNewChanges.has_value())
		{
			// Not what became of the ones before.
			status.mySync = myNewChanges->myIsPending ? SyncState::Working : SyncState::None;
			status.myIsRestartNeeded = status.myIsRestartNeeded || myNewChanges->myIsRestartNeeded;
		}
		k_spin_unlock(&myLock, key);
		return status;
	}

	void DriveTask::Synchronize(const Changes &someChanges)
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		myNewChanges = someChanges;
		k_spin_unlock(&myLock, key);
	}

	void DriveTask::AcceptRestart()
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		myIsRestartAccepted = true;
		k_spin_unlock(&myLock, key);
	}

	void DriveTask::Step(std::uint32_t anElapsedMs)
	{
		// Without the port, the drive counts as disconnected.
		if (Open(anElapsedMs))
		{
			TakeOrders();
			if (myDrive.Step(anElapsedMs, myMessages->IsWaiting()))
			{
				Serve();
			}
			PublishStatus();
		}
	}

	bool DriveTask::Open(std::uint32_t anElapsedMs)
	{
		myRetryTimeLeftMs = CountDown(myRetryTimeLeftMs, anElapsedMs);
		if (!myIsOpen && (myRetryTimeLeftMs == 0U))
		{
			myIsOpen = myProtocol->Open();
			myRetryTimeLeftMs = retryTimeMs;
			if (!myIsOpen && !myIsFailureLogged)
			{
				myIsFailureLogged = true;
				LOG_ERR("The port to the drive can't be used");
			}
		}
		return myIsOpen;
	}

	void DriveTask::TakeOrders()
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		if (myNewTarget.has_value())
		{
			// Only new ones, so that the drive notices when there are no more.
			myDrive.SetTarget(*myNewTarget);
			myNewTarget.reset();
		}
		if (myNewChanges.has_value())
		{
			myDrive.Synchronize(*myNewChanges);
			myNewChanges.reset();
			myStatus = myDrive.GetStatus();
		}
		if (myIsRestartAccepted)
		{
			myDrive.AcceptRestart();
			myIsRestartAccepted = false;
		}
		k_spin_unlock(&myLock, key);
	}

	void DriveTask::Serve()
	{
		const std::optional<Message> message{myMessages->Take()};
		if (!message.has_value())
		{
			// Its sender has just given up.
			return;
		}
		MessageReply reply;
		reply.myMessage = *message;
		switch (Check(reply.myMessage, myDrive.IsRaw()))
		{
		case Verdict::Allowed:
		{
			const std::uint32_t start{k_cycle_get_32()};
			reply.myAnswer = myDrive.Exchange(reply.myMessage) ? Answer::Reply : Answer::NoReply;
			reply.myTimeUs = k_cyc_to_us_near32(k_cycle_get_32() - start);
			break;
		}
		case Verdict::NeedsRaw:
			reply.myAnswer = Answer::NeedsRaw;
			break;
		case Verdict::Forbidden:
			reply.myAnswer = Answer::Forbidden;
			break;
		}
		myMessages->Answer(reply);
	}

	void DriveTask::PublishStatus()
	{
		const DriveStatus status{myDrive.GetStatus()};
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		myStatus = status;
		k_spin_unlock(&myLock, key);
	}
}
