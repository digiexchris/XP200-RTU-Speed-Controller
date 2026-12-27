// SPDX-License-Identifier: MIT

#include "service/station.hpp"

#include "machine/countdown.hpp"

#include <zephyr/logging/log.h>

#include <algorithm>
#include <optional>
#include <string_view>

LOG_MODULE_REGISTER(station, LOG_LEVEL_INF);

namespace Spindle
{
	namespace
	{
		constexpr std::string_view noticeText{"Gear "};
		static_assert(Gear::maxNameLength <= View::maxNoticeLength);
	}

	Station::Station(DriveTask &aDrive, Port &aPort, ChangeStore &aStore, const Gears &someGears, std::uint8_t aCountsPerStep) noexcept
		: myDrive{&aDrive}, myPort{&aPort}, myStore{&aStore}, myRecord{aStore.Load()}, myMachine{Config{}}, myPanel{aCountsPerStep}, myGears{someGears}
	{
		if (myRecord.myIsPending)
		{
			myRecord.myIsResumed = true;
			if (myMachine.StartSynchronizing())
			{
				LOG_WRN("The drive didn't get all of its new parameters. Trying again");
			}
		}
		if (myRecord.myIsPending || myRecord.myIsRestartNeeded)
		{
			myDrive->Synchronize(myRecord);
		}
		myPort->Publish(myRecord);
	}

	View Station::Step(const Pins &somePins, std::uint32_t anElapsedMs)
	{
		std::int64_t start{k_uptime_get()};
		Inputs inputs{myPanel.Update(somePins, anElapsedMs)};
		inputs.myIsConsoleActive = myPort->TakeConsoleActivity();

		const bool isSetByOther{TakeRequest()};
		const bool isSetByButton{myGearButtons.Update(inputs.myIsNextGearPressed, inputs.myIsPreviousGearPressed, myGears)};
		UpdateNotice(isSetByOther || isSetByButton, anElapsedMs);

		// After the requests, as those can change what the status means.
		const DriveStatus status{myDrive->GetStatus()};
		UpdateRecord(status);
		const Target target{myMachine.Decide(inputs, status, anElapsedMs)};
		myDrive->SetTarget(target);

		Snapshot snapshot{};
		snapshot.myPins = somePins;
		snapshot.myGears = myGears;
		snapshot.myNetwork = myPort->GetNetwork();
		snapshot.myIsRestartNeeded = status.myIsRestartNeeded;
		snapshot.myView = MakeView(myMachine, status);
		ApplyGears(myGears, snapshot.myView);
		snapshot.myView.myNotice = myNotice;
		if (inputs.myIsAlarmClearPressed && inputs.myIsJogForwardPressed && inputs.myIsJogReversePressed)
		{
			snapshot.myView.myNetwork = snapshot.myNetwork;
		}

		myLongestPassMs = std::max(myLongestPassMs, static_cast<std::uint32_t>(k_uptime_delta(&start)));
		snapshot.myLongestPassMs = myLongestPassMs;
		myPort->Publish(snapshot);
		return snapshot.myView;
	}

	bool Station::TakeRequest()
	{
		if (myPort->TakeMessageActivity())
		{
			// Someone is still busy, so it lasts longer.
			myMachine.ExtendSetup();
		}
		const std::optional<Port::Request> request{myPort->TakeRequest()};
		if (!request.has_value())
		{
			return false;
		}
		bool isDone{false};
		bool isGearChanged{false};
		switch (request->myKind)
		{
		case Port::Request::Kind::Order:
			isDone = Obey(request->myOrder, request->myValue);
			break;
		case Port::Request::Kind::Save:
			isDone = Save(request->myChanges);
			break;
		case Port::Request::Kind::SetGears:
			myGears = request->myGears;
			isDone = true;
			isGearChanged = true;
			break;
		}
		myPort->Reply(isDone);
		return isGearChanged;
	}

	bool Station::Obey(Order anOrder, std::int16_t aValue)
	{
		bool isDone{false};
		switch (anOrder)
		{
		case Order::StartSetup:
			isDone = myMachine.StartSetup();
			break;
		case Order::StopSetup:
			myMachine.StopSetup();
			isDone = true;
			break;
		case Order::StartManual:
			isDone = myMachine.StartManual(false);
			break;
		case Order::StartRaw:
			isDone = myMachine.StartManual(true);
			break;
		case Order::StopManual:
			myMachine.StopManual();
			isDone = true;
			break;
		case Order::Run:
			isDone = myMachine.Run(aValue);
			break;
		case Order::ForgetChanges:
			isDone = myMachine.StopSynchronizing();
			if (isDone)
			{
				Changes changes;
				changes.myMarker = myRecord.myMarker;
				changes.myIsRestartNeeded = myDrive->GetStatus().myIsRestartNeeded;
				Keep(changes);
			}
			break;
		case Order::ConfirmRestart:
			isDone = myDrive->GetStatus().myIsRestartNeeded;
			if (isDone)
			{
				myDrive->AcceptRestart();
			}
			break;
		}
		return isDone;
	}

	bool Station::Save(const Changes &someChanges)
	{
		Changes changes{someChanges};
		changes.myIsPending = true;
		// If a restart was needed already, that stays so.
		changes.myIsRestartNeeded = myDrive->GetStatus().myIsRestartNeeded;
		const bool isPossible{myMachine.IsSetup() || (myMachine.GetState() == State::SyncFailed)};
		// Keep them first, so that a power failure can't leave the drive with half of them.
		if (!isPossible || !myStore->Save(changes) || !myMachine.StartSynchronizing())
		{
			return false;
		}
		myRecord = changes;
		myPort->Publish(myRecord);
		myDrive->Synchronize(myRecord);
		return true;
	}

	// Writes to the store only when something is finished. The motor is off then.
	void Station::UpdateRecord(const DriveStatus &aStatus)
	{
		if (myRecord.myIsPending && myMachine.IsSynchronizing() && (aStatus.mySync == SyncState::Done))
		{
			Changes changes;
			if (aStatus.myIsRestartNeeded)
			{
				// With the parameters, as the marker may be one of them.
				changes = myRecord;
				changes.myIsPending = false;
				changes.myIsResumed = false;
				changes.myIsRestartNeeded = true;
			}
			Keep(changes);
			LOG_INF("The drive has its new parameters");
		}
		else if (!myRecord.myIsPending && myRecord.myIsRestartNeeded && !aStatus.myIsRestartNeeded)
		{
			const Changes none;
			Keep(none);
			LOG_INF("The drive has restarted");
		}
		else
		{
			// Nothing new.
		}
	}

	void Station::Keep(const Changes &someChanges)
	{
		myRecord = someChanges;
		myPort->Publish(myRecord);
		if (!myStore->Save(myRecord))
		{
			// At worst, the panel does it all again after the next power-up.
			LOG_ERR("The state of the drive's parameters could not be stored");
		}
	}

	void Station::UpdateNotice(bool anIsGearChanged, std::uint32_t anElapsedMs)
	{
		myNoticeTimeLeftMs = CountDown(myNoticeTimeLeftMs, anElapsedMs);
		if (anIsGearChanged && (static_cast<std::uint32_t>(myGears.myCount) > 0U))
		{
			// The last character stays 0.
			const std::string_view name{myGears.myGears[static_cast<std::size_t>(myGears.mySelected)].myName.data()};
			myNotice.fill('\0');
			auto next{myNotice.begin()};
			if ((noticeText.size() + name.size()) <= View::maxNoticeLength)
			{
				next = std::copy(noticeText.begin(), noticeText.end(), next);
			}
			static_cast<void>(std::copy(name.begin(), name.end(), next));
			myNoticeTimeLeftMs = noticeTimeMs;
		}
		else if (myNoticeTimeLeftMs == 0U)
		{
			myNotice.fill('\0');
		}
		else
		{
			// Still showing.
		}
	}
}
