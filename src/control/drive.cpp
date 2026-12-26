// SPDX-License-Identifier: MIT

#include "control/drive.hpp"

#include "control/settings.hpp"
#include "machine/countdown.hpp"

#include <algorithm>
#include <iterator>

namespace Spindle
{
	namespace
	{
		// This many failures in a row are no coincidence.
		constexpr std::uint32_t maxFailedCount{3U};
		constexpr std::uint32_t readParametersCode{0x03U};
		constexpr std::uint32_t writeParameterCode{0x06U};
		constexpr std::uint32_t byteBase{256U};

		// Returns true if this is the one too many. Counts no further, so that a long failure
		// is only one.
		bool CountFailure(std::uint32_t &aCount)
		{
			const bool isCounting{aCount < maxFailedCount};
			aCount = isCounting ? (aCount + 1U) : maxFailedCount;
			return isCounting && (aCount == maxFailedCount);
		}

		std::uint32_t Combine(std::uint8_t aHighByte, std::uint8_t aLowByte)
		{
			return (static_cast<std::uint32_t>(aHighByte) * byteBase) + static_cast<std::uint32_t>(aLowByte);
		}

		// Another value that is also allowed.
		std::int16_t GetOther(std::int16_t aValue)
		{
			const std::int32_t value{static_cast<std::int32_t>(aValue)};
			return static_cast<std::int16_t>(((value % 2) == 0) ? (value + 1) : (value - 1));
		}
	}

	Drive::Drive(DriveProtocol &aProtocol)
		: myProtocol{&aProtocol}
	{
	}

	void Drive::SetTarget(const Target &aTarget)
	{
		myIsAlarmClearPending = myIsAlarmClearPending || (aTarget.myAlarmClearCount != myTarget.myAlarmClearCount);
		myIsOffNeeded = myIsOffNeeded && aTarget.myIsEnabled;
		myTarget = aTarget;
		myTargetAgeMs = 0U;
	}

	bool Drive::Step(std::uint32_t anElapsedMs, bool anIsMessageWaiting)
	{
		AgeTarget(anElapsedMs);
		if (myIsRaw && !myTarget.myIsRaw)
		{
			// Anything may have changed, so start as after power-up.
			Forget();
			myState = State::Failed;
		}
		myIsRaw = myTarget.myIsRaw;
		if (myIsRaw)
		{
			return anIsMessageWaiting;
		}
		if (myStoreTimeLeftMs > 0U)
		{
			myStoreTimeLeftMs = CountDown(myStoreTimeLeftMs, anElapsedMs);
			return false;
		}

		// A stop goes first. Everything else takes turns with reading the status, so that it
		// stays up to date. If the drive refuses to stop, at least look what it does.
		const Target target{GetAllowedTarget()};
		const Write write{GetNextWrite(target)};
		const bool isRefusing{(myRefusedWriteCount > 0U) && myWasWrite};
		bool isYielded{false};
		if ((write != Write::None) && (!myWasWrite || ((write == Write::Disable) && !isRefusing)))
		{
			Send(write, target);
			myWasWrite = true;
		}
		else if (!myWasWrite && MaySync(target))
		{
			StepSync();
			myWasWrite = true;
		}
		else if (!myWasWrite && myIsAlarmClearPending && (myConfirmedEnabled == false))
		{
			ClearAlarm();
			myWasWrite = true;
		}
		else
		{
			myWasWrite = false;
			myWasYielded = anIsMessageWaiting && !myWasYielded;
			isYielded = myWasYielded;
			if (!isYielded)
			{
				ReadNext();
			}
		}
		UpdateState();
		return isYielded;
	}

	bool Drive::Exchange(Message &aMessage)
	{
		const std::uint32_t code{static_cast<std::uint32_t>(aMessage.myCode)};
		const std::uint32_t address{Combine(aMessage.myData[0], aMessage.myData[1])};
		const std::uint32_t value{Combine(aMessage.myData[2], aMessage.myData[3])};
		const bool isAnswered{myProtocol->Exchange(aMessage)};
		const bool isDone{isAnswered && (static_cast<std::uint32_t>(aMessage.myCode) == code)};
		if ((code == writeParameterCode) && (address == static_cast<std::uint32_t>(enabledParameter)))
		{
			myConfirmedEnabled = isDone ? std::optional<bool>{value != 0U} : std::nullopt;
		}
		if (isDone && (code == readParametersCode) && !myIsRaw)
		{
			HideMarker(address, aMessage);
		}
		return isAnswered;
	}

	DriveStatus Drive::GetStatus() const
	{
		DriveStatus status;
		status.myLossCount = myLossCount;
		status.myMismatchCount = myMismatchCount;
		status.myRefusalCount = myRefusalCount;
		status.mySpeed = myReportedSpeed.value_or(0);
		status.myAlarmCode = myReportedAlarmCode.value_or(0U);
		status.myMaxSpeed = myReportedMaxSpeed.value_or(0);
		status.mySyncParameter = myFailedParameter;
		status.mySync = mySync;
		status.myIsConnected = IsConnected();
		status.myIsDisabled = (myConfirmedEnabled == false);
		status.myIsRestartNeeded = myIsRestartNeeded;
		return status;
	}

	bool Drive::IsRaw() const { return myIsRaw; }

	void Drive::Synchronize(const Changes &someChanges)
	{
		myIsRestartNeeded = myIsRestartNeeded || someChanges.myIsRestartNeeded;
		myIsMarkerSet = myIsMarkerSet || someChanges.myIsRestartNeeded;
		myChanges = someChanges;
		myIsMarkerChanged = false;
		const auto end{std::next(someChanges.myChanges.begin(), static_cast<std::ptrdiff_t>(someChanges.myCount))};
		const auto marker{std::find_if(someChanges.myChanges.begin(), end, [](const Spindle::Change &aChange)
									   { return static_cast<std::uint32_t>(aChange.myParameter) == static_cast<std::uint32_t>(markerParameter); })};
		if (marker != end)
		{
			myChanges.myMarker = marker->myConfig;
			myIsMarkerChanged = true;
		}
		mySync = someChanges.myIsPending ? SyncState::Working : SyncState::None;
		myPhase = Phase::Idle;
		if (someChanges.myIsPending)
		{
			myIsStoreNeeded = someChanges.myIsResumed;
			StartPass();
		}
	}

	void Drive::AcceptRestart()
	{
		myIsRestartNeeded = false;
		if (myIsMarkerSet && (mySync != SyncState::Working))
		{
			myPhase = Phase::ResetMarker;
		}
	}

	bool Drive::IsConnected() const { return myReportedSpeed.has_value() && myReportedAlarmCode.has_value() && myReportedMaxSpeed.has_value(); }

	void Drive::AgeTarget(std::uint32_t anElapsedMs)
	{
		// Counts down from the limit, so that this can't overflow.
		const std::uint32_t timeLeftMs{CountDown(CountDown(maxTargetAgeMs + 1U, myTargetAgeMs), anElapsedMs)};
		myTargetAgeMs = CountDown(maxTargetAgeMs + 1U, timeLeftMs);
		if (timeLeftMs == 0U)
		{
			if (myTarget.myIsEnabled)
			{
				myLossCount = CountUp(myLossCount);
				Fail();
			}
			Target target;
			target.myAlarmClearCount = myTarget.myAlarmClearCount;
			myTarget = target;
		}
	}

	// After a failure, the drive stays disabled until that is also what the panel wants.
	Target Drive::GetAllowedTarget() const
	{
		Target target;
		if ((myState == State::Ready) && !myIsOffNeeded)
		{
			target = myTarget;
		}
		return target;
	}

	// The order matters: stop first, take the clamp off before setting a speed, and set
	// the speed before enabling.
	Drive::Write Drive::GetNextWrite(const Target &aTarget) const
	{
		Write write{Write::None};
		if (!aTarget.myIsEnabled && (myConfirmedEnabled != false))
		{
			write = Write::Disable;
		}
		else if (!aTarget.myIsPositionHeld && (myConfirmedHeld != false))
		{
			write = Write::Release;
		}
		else if (myConfirmedSpeed != aTarget.mySpeed)
		{
			write = Write::Speed;
		}
		else if (aTarget.myIsEnabled && (myConfirmedEnabled != true))
		{
			write = Write::Enable;
		}
		else if (aTarget.myIsPositionHeld && (myConfirmedHeld != true))
		{
			write = Write::Hold;
		}
		else
		{
			// The drive has confirmed everything.
		}
		return write;
	}

	void Drive::Send(Write aWrite, const Target &aTarget)
	{
		Reply reply{Reply::Done};
		switch (aWrite)
		{
		case Write::Disable:
		case Write::Enable:
			reply = myProtocol->SetEnabled(aTarget.myIsEnabled);
			myConfirmedEnabled = (reply == Reply::Done) ? std::optional<bool>{aTarget.myIsEnabled} : std::nullopt;
			break;
		case Write::Release:
		case Write::Hold:
			reply = myProtocol->SetPositionHeld(aTarget.myIsPositionHeld);
			myConfirmedHeld = (reply == Reply::Done) ? std::optional<bool>{aTarget.myIsPositionHeld} : std::nullopt;
			break;
		case Write::Speed:
			reply = myProtocol->SetSpeed(aTarget.mySpeed);
			myConfirmedSpeed = (reply == Reply::Done) ? std::optional<std::int16_t>{aTarget.mySpeed} : std::nullopt;
			break;
		case Write::None:
			break;
		}
		if (reply == Reply::Refused)
		{
			myMissedWriteCount = 0U;
			if (CountFailure(myRefusedWriteCount))
			{
				myRefusalCount = CountUp(myRefusalCount);
				Fail();
			}
		}
		else
		{
			NoteWrite(reply);
		}
	}

	// Tried once per press. If the cause is still there, the drive refuses.
	void Drive::ClearAlarm()
	{
		if (myProtocol->ClearAlarm() == Reply::Done)
		{
			myNextRead = Read::AlarmCode;
		}
		myIsAlarmClearPending = false;
	}

	void Drive::ReadNext()
	{
		bool isAnswered{false};
		switch (myNextRead)
		{
		case Read::Speed:
		{
			const std::optional<std::int16_t> speed{myProtocol->ReadSpeed()};
			isAnswered = speed.has_value();
			myReportedSpeed = isAnswered ? speed : myReportedSpeed;
			myNextRead = Read::AlarmCode;
			break;
		}
		case Read::AlarmCode:
		{
			const std::optional<std::uint16_t> alarmCode{myProtocol->ReadAlarmCode()};
			isAnswered = alarmCode.has_value();
			myReportedAlarmCode = isAnswered ? alarmCode : myReportedAlarmCode;
			myNextRead = TakeNextCheck();
			break;
		}
		case Read::MaxSpeed:
		{
			const std::optional<std::int16_t> maxSpeed{ReadValue(maxSpeedParameter)};
			isAnswered = maxSpeed.has_value();
			myReportedMaxSpeed = isAnswered ? maxSpeed : myReportedMaxSpeed;
			myNextRead = Read::Speed;
			break;
		}
		// If the drive isn't set as it had confirmed, someone else did that. What it had
		// confirmed doesn't count any more, so it is sent again.
		case Read::Enabled:
		{
			constexpr std::int16_t disabled{0};
			const std::optional<std::int16_t> value{ReadValue(enabledParameter)};
			isAnswered = value.has_value();
			const std::optional<bool> isEnabled{isAnswered ? std::optional<bool>{value != disabled} : std::nullopt};
			if (isAnswered && myConfirmedEnabled.has_value() && (isEnabled != myConfirmedEnabled))
			{
				myConfirmedEnabled.reset();
				NoteMismatch();
			}
			myNextRead = Read::Speed;
			break;
		}
		case Read::SetSpeed:
		{
			const std::optional<std::int16_t> speed{ReadValue(speedParameter)};
			isAnswered = speed.has_value();
			if (isAnswered && myConfirmedSpeed.has_value() && (speed != myConfirmedSpeed))
			{
				myConfirmedSpeed.reset();
				NoteMismatch();
			}
			myNextRead = Read::Speed;
			break;
		}
		case Read::Marker:
		{
			const std::optional<std::int16_t> marker{ReadValue(markerParameter)};
			isAnswered = marker.has_value();
			if (marker == myChanges.myMarker)
			{
				// Our own value is gone.
				myIsMarkerSet = false;
				myIsRestartNeeded = false;
			}
			myNextRead = Read::Speed;
			break;
		}
		}
		NoteRead(isAnswered);
	}

	// These change rarely, so they take turns: one of them after each reading of the speed
	// and alarm.
	Drive::Read Drive::TakeNextCheck()
	{
		Read check{myNextCheck};
		if ((check == Read::Marker) && !(myIsMarkerSet && (mySync != SyncState::Working)))
		{
			check = Read::MaxSpeed;
		}
		// Look for a new maximum only while the drive is disabled, so that it can't change
		// the speed of a running spindle.
		if ((check == Read::MaxSpeed) && !(myConfirmedEnabled == false))
		{
			check = Read::Enabled;
		}
		if (!myReportedMaxSpeed.has_value())
		{
			// Without it, the drive doesn't count as connected.
			check = Read::MaxSpeed;
		}

		switch (check)
		{
		case Read::MaxSpeed:
			myNextCheck = Read::Enabled;
			break;
		case Read::Enabled:
			myNextCheck = Read::SetSpeed;
			break;
		case Read::SetSpeed:
			myNextCheck = Read::Marker;
			break;
		case Read::Speed:
		case Read::AlarmCode:
		case Read::Marker:
			myNextCheck = Read::MaxSpeed;
			break;
		}
		return check;
	}

	std::optional<std::int16_t> Drive::ReadValue(std::uint16_t aParameter)
	{
		std::int16_t value{0};
		return (myProtocol->ReadParameter(aParameter, value) == Reply::Done) ? std::optional<std::int16_t>{value} : std::nullopt;
	}

	void Drive::NoteMismatch()
	{
		myMismatchCount = CountUp(myMismatchCount);
		Fail();
	}

	void Drive::NoteWrite(Reply aReply)
	{
		if (aReply == Reply::Missing)
		{
			if (CountFailure(myMissedWriteCount))
			{
				Lose();
			}
		}
		else
		{
			myMissedWriteCount = 0U;
			myRefusedWriteCount = 0U;
		}
	}

	void Drive::NoteRead(bool anIsAnswered)
	{
		if (anIsAnswered)
		{
			myMissedReadCount = 0U;
		}
		else if (CountFailure(myMissedReadCount))
		{
			Lose();
		}
		else
		{
			// It may be a coincidence.
		}
	}

	// The drive may have been switched off and on, so nothing it said still counts.
	void Drive::Lose()
	{
		myLossCount = IsConnected() ? CountUp(myLossCount) : myLossCount;
		Forget();
		Fail();
		myIsAlarmClearPending = false;
		if (mySync == SyncState::Working)
		{
			// It may have lost the new parameters too.
			myChanges.myIsResumed = true;
			myIsStoreNeeded = true;
			StartPass();
		}
	}

	void Drive::Fail()
	{
		myState = State::Failed;
		myIsOffNeeded = true;
	}

	void Drive::Forget()
	{
		myReportedSpeed.reset();
		myReportedAlarmCode.reset();
		myReportedMaxSpeed.reset();
		myConfirmedSpeed.reset();
		myConfirmedEnabled.reset();
		myConfirmedHeld.reset();
	}

	void Drive::UpdateState()
	{
		if ((myState == State::Failed) && (myConfirmedEnabled == false))
		{
			myState = State::Connecting;
		}
		if ((myState == State::Connecting) && IsConnected())
		{
			myState = State::Ready;
		}
	}

	// The marker has another value than the one that is stored, but that is only our own.
	void Drive::HideMarker(std::uint32_t aFirst, Message &aReply) const
	{
		// The first byte of the reply is the number of bytes after it.
		const std::uint32_t marker{static_cast<std::uint32_t>(markerParameter)};
		const std::uint32_t position{(marker >= aFirst) ? (((marker - aFirst) * 2U) + 1U) : static_cast<std::uint32_t>(Message::maxLength)};
		if (myIsMarkerSet && (position < static_cast<std::uint32_t>(aReply.myLength)) && (position < (Message::maxLength - 1U)))
		{
			const std::uint32_t value{static_cast<std::uint32_t>(static_cast<std::uint16_t>(myChanges.myMarker))};
			aReply.myData[static_cast<std::size_t>(position)] = static_cast<std::uint8_t>(value / byteBase);
			aReply.myData[static_cast<std::size_t>(position) + 1U] = static_cast<std::uint8_t>(value % byteBase);
		}
	}

	// Everything is stored, so the drive must be disabled, with no speed or clamp.
	bool Drive::MaySync(const Target &aTarget) const
	{
		const bool isAllowed{aTarget.myIsSyncAllowed || (mySync != SyncState::Working)};
		return (myPhase != Phase::Idle) && isAllowed && !aTarget.myIsEnabled && (myState == State::Ready) && (GetNextWrite(aTarget) == Write::None) && (aTarget.mySpeed == 0);
	}

	void Drive::StepSync()
	{
		switch (myPhase)
		{
		case Phase::Idle:
			break;
		case Phase::FindMarker:
			FindMarker();
			break;
		case Phase::ResetMarker:
			ResetMarker();
			break;
		case Phase::Compare:
			Compare();
			break;
		case Phase::Change:
			Change();
			break;
		case Phase::Check:
			Check();
			break;
		case Phase::Store:
			Store();
			break;
		case Phase::Mark:
			Mark();
			break;
		}
	}

	// Goes through all parameters. After storing them once more, to see that the drive still
	// has them all: only then is there nothing left to store.
	void Drive::StartPass()
	{
		myTryCount = 0U;
		myChangeIndex = 0U;
		myPhase = Phase::FindMarker;
		if (myIsMarkerChanged)
		{
			myIsMarkerSet = false;
			myPhase = Phase::Compare;
		}
	}

	void Drive::FindMarker()
	{
		std::int16_t value{0};
		const Reply reply{myProtocol->ReadParameter(markerParameter, value)};
		if (reply != Reply::Done)
		{
			NoteTry(reply, markerParameter);
		}
		else if (value != myChanges.myMarker)
		{
			myPhase = Phase::ResetMarker;
		}
		else
		{
			NoteWrite(reply);
			myIsMarkerSet = false;
			myPhase = Phase::Compare;
		}
	}

	void Drive::ResetMarker()
	{
		const Reply reply{myProtocol->WriteParameter(markerParameter, myChanges.myMarker)};
		if (reply == Reply::Done)
		{
			NoteWrite(reply);
			myIsMarkerSet = false;
			myPhase = (mySync == SyncState::Working) ? Phase::Compare : Phase::Idle;
		}
		else
		{
			NoteTry(reply, markerParameter);
		}
	}

	void Drive::Compare()
	{
		if (!IsChangeLeft())
		{
			EndPass();
			return;
		}
		const Spindle::Change &change{myChanges.myChanges[myChangeIndex]};
		std::int16_t value{0};
		const Reply reply{myProtocol->ReadParameter(change.myParameter, value)};
		if (reply != Reply::Done)
		{
			NoteTry(reply, change.myParameter);
		}
		else if (value != change.myConfig)
		{
			myPhase = Phase::Change;
		}
		else
		{
			NoteWrite(reply);
			NextParameter();
		}
	}

	void Drive::Change()
	{
		const Spindle::Change &change{myChanges.myChanges[myChangeIndex]};
		const Reply reply{myProtocol->WriteParameter(change.myParameter, change.myConfig)};
		myIsStoreNeeded = true;
		myIsRestartNeeded = myIsRestartNeeded || NeedsRestart(change.myParameter);
		if (reply == Reply::Done)
		{
			NoteWrite(reply);
			myPhase = Phase::Check;
		}
		else
		{
			NoteTry(reply, change.myParameter);
		}
	}

	void Drive::Check()
	{
		const Spindle::Change &change{myChanges.myChanges[myChangeIndex]};
		std::int16_t value{0};
		const Reply reply{myProtocol->ReadParameter(change.myParameter, value)};
		if ((reply == Reply::Done) && (value == change.myConfig))
		{
			NoteWrite(reply);
			NextParameter();
		}
		else
		{
			NoteTry(reply, change.myParameter);
		}
	}

	bool Drive::IsChangeLeft() const { return static_cast<std::uint32_t>(myChangeIndex) < static_cast<std::uint32_t>(myChanges.myCount); }

	void Drive::NextParameter()
	{
		const Spindle::Change &change{myChanges.myChanges[myChangeIndex]};
		// Perhaps written before the panel or the drive lost its power.
		myIsRestartNeeded = myIsRestartNeeded || (myChanges.myIsResumed && NeedsRestart(change.myParameter));
		myTryCount = 0U;
		myChangeIndex = static_cast<std::uint8_t>(static_cast<std::uint32_t>(myChangeIndex) + 1U);
		myPhase = Phase::Compare;
		if (!IsChangeLeft())
		{
			EndPass();
		}
	}

	void Drive::EndPass()
	{
		if (myIsStoreNeeded)
		{
			myPhase = Phase::Store;
		}
		else if (myIsRestartNeeded)
		{
			myPhase = Phase::Mark;
		}
		else
		{
			myPhase = Phase::Idle;
			mySync = SyncState::Done;
		}
	}

	void Drive::Store()
	{
		const Reply reply{myProtocol->StoreParameters()};
		if (reply == Reply::Done)
		{
			NoteWrite(reply);
			myStoreTimeLeftMs = storeTimeMs;
			myIsStoreNeeded = false;
			StartPass();
		}
		else
		{
			constexpr std::uint16_t noParameter{0U};
			NoteTry(reply, noParameter);
		}
	}

	void Drive::Mark()
	{
		const Reply reply{myProtocol->WriteParameter(markerParameter, GetOther(myChanges.myMarker))};
		if (reply == Reply::Done)
		{
			NoteWrite(reply);
			myIsMarkerSet = true;
			myPhase = Phase::Idle;
			mySync = SyncState::Done;
		}
		else
		{
			NoteTry(reply, markerParameter);
		}
	}

	// The drive doesn't have it, or doesn't let us change it. Then someone has to say when it
	// has restarted.
	void Drive::SkipMarker()
	{
		const bool isLast{myPhase == Phase::Mark};
		myIsMarkerSet = false;
		myTryCount = 0U;
		myPhase = (isLast || (mySync != SyncState::Working)) ? Phase::Idle : Phase::Compare;
		mySync = isLast ? SyncState::Done : mySync;
	}

	// A message about a parameter didn't work.
	void Drive::NoteTry(Reply aReply, std::uint16_t aParameter)
	{
		if (aReply == Reply::Missing)
		{
			NoteWrite(aReply);
			if ((myMissedReadCount > 0U) || (mySync != SyncState::Working))
			{
				// Nothing works, so it isn't this parameter's fault. Or nobody waits for it, so
				// there is no hurry.
				return;
			}
		}
		const bool isMarker{(myPhase == Phase::FindMarker) || (myPhase == Phase::ResetMarker) || (myPhase == Phase::Mark)};
		if (isMarker && (aReply == Reply::Refused))
		{
			SkipMarker();
		}
		else if (CountFailure(myTryCount))
		{
			mySync = SyncState::Failed;
			myPhase = Phase::Idle;
			myFailedParameter = aParameter;
		}
		else if ((myPhase == Phase::Change) || (myPhase == Phase::Check))
		{
			myPhase = Phase::Compare;
		}
		else
		{
			// The same again.
		}
	}
}
