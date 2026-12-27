// SPDX-License-Identifier: MIT

#ifndef SERVICE_PORT_HPP
#define SERVICE_PORT_HPP

// Lets other threads ask the control thread and the drive's thread for something. Only the
// drive's thread uses Modbus.

#include "control/changes.hpp"
#include "control/message.hpp"
#include "service/commands.hpp"
#include "service/gears.hpp"
#include "service/mailbox.hpp"

#include <zephyr/kernel.h>

#include <atomic>
#include <cstdint>

namespace Spindle
{
	struct MessageReply
	{
		Message myMessage;
		std::uint32_t myTimeUs{0U};
		Answer myAnswer{Answer::NoReply};
	};

	using MessageBox = Mailbox<Message, MessageReply>;

	class Port final : public Backend
	{
	public:
		struct Request
		{
			enum class Kind : std::uint8_t
			{
				Order,
				Save,
				SetGears
			};

			Changes myChanges;
			Gears myGears;
			std::int16_t myValue{0};
			Kind myKind{Kind::Order};
			Order myOrder{Order::StopSetup};
		};

		// For the other threads. These wait, but not for ever.
		[[nodiscard]] Answer Ask(Message &aMessage, std::uint32_t &aTimeUs) override;
		[[nodiscard]] bool Give(Order anOrder, std::int16_t aValue) override;
		[[nodiscard]] bool Save(const Changes &someChanges) override;
		[[nodiscard]] Changes GetChanges() override;
		[[nodiscard]] Snapshot GetSnapshot() override;
		// Returns false if the gears aren't valid.
		[[nodiscard]] bool SetGears(const Gears &someGears);
		// Someone is typing.
		void NoteConsole();
		void Publish(const NetworkStatus &aStatus);

		// For the control thread. These never wait.
		[[nodiscard]] std::optional<Request> TakeRequest();
		void Reply(bool anIsDone);
		void Publish(const Snapshot &aSnapshot);
		void Publish(const Changes &someChanges);
		[[nodiscard]] NetworkStatus GetNetwork();
		// Whether that happened since the last time.
		[[nodiscard]] bool TakeConsoleActivity();
		[[nodiscard]] bool TakeMessageActivity();

		// For the drive's thread.
		[[nodiscard]] MessageBox &GetMessages() & noexcept;

	private:
		[[nodiscard]] bool Call(const Request &aRequest);

		Mailbox<Request, bool> myRequests{};
		MessageBox myMessages{};
		k_spinlock myLock{}; // for the copies
		Changes myChanges;
		Snapshot mySnapshot{};
		NetworkStatus myNetwork;
		std::atomic<bool> myIsConsoleActive{false};
		std::atomic<bool> myIsMessageSent{false};
	};
}

#endif
