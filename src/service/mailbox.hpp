// SPDX-License-Identifier: MIT

#ifndef SERVICE_MAILBOX_HPP
#define SERVICE_MAILBOX_HPP

// Where other threads ask one thread for something, and wait for its answer. One at a time,
// and not for ever: what that thread didn't get around to in time isn't done later either.

#include "machine/countdown.hpp"

#include <zephyr/kernel.h>

#include <cstdint>
#include <optional>

namespace Spindle
{
	class Lock
	{
	public:
		explicit Lock(k_mutex &aMutex) noexcept
			: myMutex{&aMutex}
		{
			static_cast<void>(k_mutex_lock(myMutex, K_FOREVER));
		}
		~Lock() { static_cast<void>(k_mutex_unlock(myMutex)); }
		Lock(const Lock &) = delete;
		Lock(Lock &&) = delete;
		Lock &operator=(const Lock &) = delete;
		Lock &operator=(Lock &&) = delete;

	private:
		k_mutex *myMutex;
	};

	// Must exist for as long as the program runs.
	template <typename Request, typename Reply>
	class Mailbox
	{
	public:
		// The other thread waits a bit longer than a request stays valid, so that nothing is
		// done after it has given up.
		static constexpr std::int64_t maxAgeMs{900};
		static constexpr std::int64_t maxWaitMs{1200};

		Mailbox() noexcept
		{
			static_cast<void>(k_mutex_init(&myCallers));
			k_msgq_init(&myRequests, reinterpret_cast<char *>(&myRequestBuffer), sizeof(Letter), 1U);
			k_msgq_init(&myReplies, reinterpret_cast<char *>(&myReplyBuffer), sizeof(Answered), 1U);
		}
		Mailbox(const Mailbox &) = delete;
		Mailbox(Mailbox &&) = delete;
		Mailbox &operator=(const Mailbox &) = delete;
		Mailbox &operator=(Mailbox &&) = delete;

		// For the other threads. Returns nothing if there was no answer.
		[[nodiscard]] std::optional<Reply> Ask(const Request &aRequest)
		{
			const Lock lock{myCallers};
			myLastId = CountUp(myLastId);
			const Letter letter{sys_timepoint_calc(K_MSEC(maxAgeMs)), myLastId, aRequest};
			const k_timepoint_t deadline{sys_timepoint_calc(K_MSEC(maxWaitMs))};

			// There may be an old request, or an answer that came too late.
			k_msgq_purge(&myRequests);
			k_msgq_purge(&myReplies);
			static_cast<void>(k_msgq_put(&myRequests, &letter, K_NO_WAIT));
			Answered answered{};
			bool isReceived{k_msgq_get(&myReplies, &answered, sys_timepoint_timeout(deadline)) == 0};
			while (isReceived && (answered.myId != letter.myId))
			{
				isReceived = (k_msgq_get(&myReplies, &answered, sys_timepoint_timeout(deadline)) == 0);
			}
			return isReceived ? std::optional<Reply>{answered.myReply} : std::nullopt;
		}

		// For the one thread that answers. These never wait.
		[[nodiscard]] bool IsWaiting()
		{
			// If one was still waiting, its thread has given up.
			myIsWaiting = (k_msgq_get(&myRequests, &myLetter, K_NO_WAIT) == 0) || myIsWaiting;
			myIsWaiting = myIsWaiting && !sys_timepoint_expired(myLetter.myEnd);
			return myIsWaiting;
		}

		[[nodiscard]] std::optional<Request> Take()
		{
			const bool isTaken{this->IsWaiting()};
			myIsWaiting = false;
			return isTaken ? std::optional<Request>{myLetter.myRequest} : std::nullopt;
		}

		// Call this once after each Take.
		void Answer(const Reply &aReply)
		{
			// Don't empty the queue first: that would wake the other thread without a reply.
			// It is only full if that thread has given up.
			const Answered answered{myLetter.myId, aReply};
			static_cast<void>(k_msgq_put(&myReplies, &answered, K_NO_WAIT));
		}

	private:
		struct Letter
		{
			k_timepoint_t myEnd{}; // until then, its thread waits
			std::uint32_t myId{0U};
			Request myRequest{};
		};

		struct Answered
		{
			std::uint32_t myId{0U};
			Reply myReply{};
		};

		k_mutex myCallers{}; // one at a time
		k_msgq myRequests{};
		k_msgq myReplies{};
		Letter myRequestBuffer{};
		Letter myLetter{}; // the last one
		Answered myReplyBuffer{};
		std::uint32_t myLastId{0U};
		bool myIsWaiting{false};
	};
}

#endif
