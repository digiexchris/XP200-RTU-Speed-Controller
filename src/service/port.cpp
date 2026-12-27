// SPDX-License-Identifier: MIT

#include "service/port.hpp"

namespace Spindle
{
	Answer Port::Ask(Message &aMessage, std::uint32_t &aTimeUs)
	{
		myIsMessageSent = true;
		const MessageReply none;
		const MessageReply reply{myMessages.Ask(aMessage).value_or(none)};
		aTimeUs = reply.myTimeUs;
		if (reply.myAnswer == Answer::Reply)
		{
			aMessage = reply.myMessage;
		}
		return reply.myAnswer;
	}

	bool Port::Give(Order anOrder, std::int16_t aValue)
	{
		Request request{};
		request.myKind = Request::Kind::Order;
		request.myOrder = anOrder;
		request.myValue = aValue;
		return Call(request);
	}

	bool Port::Save(const Changes &someChanges)
	{
		Request request{};
		request.myKind = Request::Kind::Save;
		request.myChanges = someChanges;
		return Call(request);
	}

	bool Port::SetGears(const Gears &someGears)
	{
		Request request{};
		request.myKind = Request::Kind::SetGears;
		request.myGears = someGears;
		return IsValid(someGears) ? Call(request) : false;
	}

	bool Port::Call(const Request &aRequest) { return myRequests.Ask(aRequest).value_or(false); }

	Changes Port::GetChanges()
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		const Changes changes{myChanges};
		k_spin_unlock(&myLock, key);
		return changes;
	}

	Snapshot Port::GetSnapshot()
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		const Snapshot snapshot{mySnapshot};
		k_spin_unlock(&myLock, key);
		return snapshot;
	}

	void Port::Publish(const Snapshot &aSnapshot)
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		mySnapshot = aSnapshot;
		k_spin_unlock(&myLock, key);
	}

	void Port::Publish(const Changes &someChanges)
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		myChanges = someChanges;
		k_spin_unlock(&myLock, key);
	}

	NetworkStatus Port::GetNetwork()
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		const NetworkStatus status{myNetwork};
		k_spin_unlock(&myLock, key);
		return status;
	}

	void Port::Publish(const NetworkStatus &aStatus)
	{
		const k_spinlock_key_t key{k_spin_lock(&myLock)};
		myNetwork = aStatus;
		k_spin_unlock(&myLock, key);
	}

	std::optional<Port::Request> Port::TakeRequest() { return myRequests.Take(); }
	void Port::Reply(bool anIsDone) { myRequests.Answer(anIsDone); }

	void Port::NoteConsole() { myIsConsoleActive = true; }
	bool Port::TakeConsoleActivity() { return myIsConsoleActive.exchange(false); }
	bool Port::TakeMessageActivity() { return myIsMessageSent.exchange(false); }

	MessageBox &Port::GetMessages() & noexcept { return myMessages; }
}
