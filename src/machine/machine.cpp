// SPDX-License-Identifier: MIT

#include "machine/machine.hpp"

#include "machine/countdown.hpp"

#include <algorithm>

namespace Spindle
{
	namespace
	{
		constexpr std::int16_t minDriveSpeed{0};
		constexpr std::int16_t minPercent{0};
		constexpr std::int16_t maxPercent{100};
		constexpr std::int16_t maxDriveSpeed{5000}; // the most Pr137 accepts

		enum class Direction : std::uint8_t
		{
			None,
			Forward,
			Reverse
		};

		Direction GetRunDirection(SelectorPosition aPosition)
		{
			Direction direction{Direction::None};
			switch (aPosition)
			{
			case SelectorPosition::Off:
			case SelectorPosition::Unknown:
				break;
			case SelectorPosition::Forward:
				direction = Direction::Forward;
				break;
			case SelectorPosition::Reverse:
				direction = Direction::Reverse;
				break;
			}
			return direction;
		}

		// Pressing both buttons is no jog.
		Direction GetJogDirection(const Inputs &someInputs)
		{
			Direction direction{Direction::None};
			if (someInputs.myIsJogForwardPressed != someInputs.myIsJogReversePressed)
			{
				direction = someInputs.myIsJogForwardPressed ? Direction::Forward : Direction::Reverse;
			}
			return direction;
		}

		std::int16_t GetSigned(std::int16_t aSpeed, bool anIsReversed)
		{
			return anIsReversed ? static_cast<std::int16_t>(-aSpeed) : aSpeed;
		}

		// Neither may be negative.
		std::int16_t GetPart(std::int16_t aSpeed, std::int16_t aPercent)
		{
			const std::uint32_t speed{(aSpeed > 0) ? static_cast<std::uint32_t>(aSpeed) : 0U};
			const std::uint32_t percent{(aPercent > 0) ? static_cast<std::uint32_t>(aPercent) : 0U};
			const std::uint32_t scaled{speed * percent};
			return static_cast<std::int16_t>(scaled / 100U);
		}

		std::int16_t Adjust(std::int16_t aValue, std::int32_t aStepCount, std::int16_t aStep, std::int16_t aMin, std::int16_t aMax)
		{
			// 64 bits, so that no step count can overflow.
			const std::int64_t change{static_cast<std::int64_t>(aStepCount) * aStep};
			if (change > (static_cast<std::int64_t>(aMax) - aValue))
			{
				return aMax;
			}
			if (change < (static_cast<std::int64_t>(aMin) - aValue))
			{
				return aMin;
			}
			return static_cast<std::int16_t>(aValue + static_cast<std::int16_t>(change));
		}
	}

	std::string_view GetName(State aState)
	{
		std::string_view name{};
		switch (aState)
		{
		case State::Interlocked:
			name = "interlocked";
			break;
		case State::Stopped:
			name = "stopped";
			break;
		case State::Holding:
			name = "holding";
			break;
		case State::Running:
			name = "running";
			break;
		case State::Jogging:
			name = "jogging";
			break;
		case State::Stopping:
			name = "stopping";
			break;
		case State::EStopped:
			name = "estopped";
			break;
		case State::Alarm:
			name = "alarm";
			break;
		case State::Disconnected:
			name = "disconnected";
			break;
		case State::Mismatch:
			name = "mismatch";
			break;
		case State::Refused:
			name = "refused";
			break;
		case State::ConsoleLost:
			name = "consolelost";
			break;
		case State::Setup:
			name = "setup";
			break;
		case State::Synchronizing:
			name = "synchronizing";
			break;
		case State::SyncFailed:
			name = "syncfailed";
			break;
		case State::RestartNeeded:
			name = "restartneeded";
			break;
		case State::Raw:
			name = "raw";
			break;
		}
		return name;
	}

	bool IsIdle(State aState)
	{
		return (aState != State::Running) && (aState != State::Jogging) && (aState != State::Stopping) && (aState != State::Holding) && (aState != State::Raw);
	}

	bool IsValid(const Config &aConfig)
	{
		const bool isSpeedValid{(aConfig.mySpeedPercentStep > 0) && (aConfig.mySpeedPercentStep <= 100)};
		const bool isJogValid{(aConfig.myMinJogPercent > 0) && (aConfig.myMinJogPercent <= aConfig.myDefaultJogPercent) &&
							  (aConfig.myDefaultJogPercent <= aConfig.myMaxJogPercent) && (aConfig.myMaxJogPercent <= 100) &&
							  (aConfig.myJogPercentStep > 0) &&
							  (aConfig.myMinJogSpeed > 0) && (aConfig.myMinJogSpeed <= maxDriveSpeed)};
		const bool isStopValid{(aConfig.myStandstillSpeed >= 0) && (aConfig.myStandstillSpeed <= maxDriveSpeed) &&
							   (aConfig.myStandstillTimeMs > 0U) && (aConfig.myStandstillTimeMs < aConfig.myStopTimeoutMs)};
		return isSpeedValid && isJogValid && isStopValid;
	}

	Machine::Machine(const Config &aConfig)
		: myConfig{IsValid(aConfig) ? aConfig : Config{}}, myJogPercent{myConfig.myDefaultJogPercent}
	{
	}

	Target Machine::Decide(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs)
	{
		const bool isHoldToggled{someInputs.myIsHoldPressed && !myWasHoldPressed};
		const bool isClearPressed{someInputs.myIsAlarmClearPressed && !myWasAlarmClearPressed};
		myWasHoldPressed = someInputs.myIsHoldPressed;
		myWasAlarmClearPressed = someInputs.myIsAlarmClearPressed;
		// Alarm clear and both jog buttons together show the panel's address. The motor must
		// not turn if someone doesn't press or release them at the same time.
		const bool isJogPressed{someInputs.myIsJogForwardPressed || someInputs.myIsJogReversePressed};
		myIsJogBlocked = someInputs.myIsAlarmClearPressed || (myIsJogBlocked && isJogPressed);
		myIsReleased = (someInputs.mySelector == SelectorPosition::Off) && !isJogPressed;

		NoteFaults(someInputs, aStatus, anElapsedMs);
		UpdateMode(someInputs, aStatus, anElapsedMs);
		Clear(isClearPressed && !someInputs.myIsEStopPressed, aStatus, anElapsedMs);

		const std::optional<State> obstacle{GetObstacle(someInputs, aStatus)};
		if (obstacle.has_value())
		{
			myState = obstacle.value();
			myIsHoldOn = false;
		}
		else
		{
			UpdateActive(GetControls(someInputs), aStatus, anElapsedMs, isHoldToggled && (myMode == Mode::Normal));
		}
		if ((myMode == Mode::LeavingManual) && IsIdle(myState))
		{
			EndManual();
		}
		myLossCount = aStatus.myLossCount;

		if (aStatus.myIsConnected)
		{
			myMaxSpeed = std::clamp(aStatus.myMaxSpeed, minDriveSpeed, maxDriveSpeed);
		}
		if (myMode == Mode::Normal)
		{
			UpdateEncoder(someInputs.myEncoderSteps);
		}
		UpdateAdvice(someInputs.myIsEStopPressed, aStatus.myIsDisabled);
		return MakeTarget();
	}

	bool Machine::StartSetup()
	{
		if ((myMode == Mode::Normal) && IsIdle(myState) && myIsReleased)
		{
			myMode = Mode::Setup;
		}
		ExtendSetup();
		return IsSetup();
	}

	void Machine::ExtendSetup()
	{
		if (myMode == Mode::Setup)
		{
			mySetupTimeLeftMs = setupTimeMs;
		}
	}

	void Machine::StopSetup()
	{
		if (myMode == Mode::Setup)
		{
			myMode = Mode::Normal;
		}
	}

	bool Machine::IsSetup() const { return myMode == Mode::Setup; }

	bool Machine::StartSynchronizing()
	{
		if ((myMode == Mode::Setup) || (myMode == Mode::SyncFailed) || ((myMode == Mode::Normal) && IsIdle(myState)))
		{
			myMode = Mode::Synchronizing;
		}
		return IsSynchronizing();
	}

	bool Machine::StopSynchronizing()
	{
		const bool isFailed{myMode == Mode::SyncFailed};
		myMode = isFailed ? Mode::Normal : myMode;
		return isFailed;
	}

	bool Machine::IsSynchronizing() const { return myMode == Mode::Synchronizing; }

	bool Machine::StartManual(bool anIsRaw)
	{
		const bool isReady{(myState == State::Stopped) || (myState == State::Interlocked)};
		const bool isPossible{anIsRaw ? (IsIdle(myState) && (myState != State::EStopped) && !myFaults.myIsEStopped) : isReady};
		if ((myMode == Mode::Normal) && isPossible)
		{
			myMode = anIsRaw ? Mode::Raw : Mode::Manual;
			myManualPercent = 0;
			mySilenceMs = 0U;
			return true;
		}
		return false;
	}

	void Machine::StopManual()
	{
		if ((myMode == Mode::Manual) && !IsIdle(myState))
		{
			// Brake first.
			myMode = Mode::LeavingManual;
		}
		else if ((myMode == Mode::Manual) || (myMode == Mode::Raw))
		{
			EndManual();
		}
		else
		{
			// Nothing to leave, or already leaving.
		}
	}

	bool Machine::IsManual() const { return (myMode == Mode::Manual) || (myMode == Mode::LeavingManual) || (myMode == Mode::Raw); }

	bool Machine::Run(std::int16_t aSpeedPercent)
	{
		const bool isPossible{(myMode == Mode::Manual) && (aSpeedPercent >= -maxPercent) && (aSpeedPercent <= maxPercent)};
		if (isPossible)
		{
			myManualPercent = aSpeedPercent;
			mySilenceMs = 0U;
		}
		return isPossible;
	}

	State Machine::GetState() const { return myState; }
	Advice Machine::GetAdvice() const { return myAdvice; }
	std::int16_t Machine::GetSpeedPercent() const { return mySpeedPercent; }
	std::int16_t Machine::GetJogPercent() const { return myJogPercent; }
	bool Machine::IsHoldOn() const { return myIsHoldOn; }
	bool Machine::IsReversed() const { return myIsReversed; }

	std::uint16_t Machine::GetDetail() const
	{
		std::uint16_t detail{0U};
		if (myState == State::Alarm)
		{
			detail = myAlarmCode;
		}
		if (myState == State::SyncFailed)
		{
			detail = mySyncParameter;
		}
		return detail;
	}

	std::int16_t Machine::GetSelectedSpeed() const
	{
		const bool isByConsole{(myMode == Mode::Manual) || (myMode == Mode::LeavingManual)};
		const std::int16_t manualPercent{GetSigned(myManualPercent, myManualPercent < 0)};
		return GetPart(myMaxSpeed, isByConsole ? manualPercent : mySpeedPercent);
	}

	// While someone sends messages by hand, only the e-stop counts.
	void Machine::NoteFaults(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs)
	{
		myStartTimeLeftMs = someInputs.myIsEStopPressed ? CountDown(myStartTimeLeftMs, anElapsedMs) : 0U;
		if (someInputs.myIsEStopPressed && (myStartTimeLeftMs == 0U))
		{
			myFaults.myIsEStopped = true;
		}
		if (myMode != Mode::Raw)
		{
			if (aStatus.myAlarmCode != 0U)
			{
				myFaults.myIsAlarm = true;
				myAlarmCode = aStatus.myAlarmCode;
			}
			myFaults.myIsMismatch = myFaults.myIsMismatch || (aStatus.myMismatchCount != myMismatchCount);
			myFaults.myIsRefused = myFaults.myIsRefused || (aStatus.myRefusalCount != myRefusalCount);
		}
		myMismatchCount = aStatus.myMismatchCount;
		myRefusalCount = aStatus.myRefusalCount;
	}

	void Machine::UpdateMode(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs)
	{
		mySetupTimeLeftMs = CountDown(mySetupTimeLeftMs, anElapsedMs);
		if (mySetupTimeLeftMs == 0U)
		{
			StopSetup();
		}
		if ((myMode == Mode::Synchronizing) && (aStatus.mySync == SyncState::Done))
		{
			myMode = Mode::Normal;
		}
		if ((myMode == Mode::Synchronizing) && (aStatus.mySync == SyncState::Failed))
		{
			myMode = Mode::SyncFailed;
			mySyncParameter = aStatus.mySyncParameter;
		}

		if (IsManual())
		{
			const bool isMotorOn{(myMode == Mode::Raw) ? !aStatus.myIsDisabled : !IsIdle(myState)};
			const std::uint32_t maxSilenceMs{isMotorOn ? motorOnSilenceMs : motorOffSilenceMs};
			// First the time left, so that this can't overflow.
			const std::uint32_t timeLeftMs{CountDown(CountDown(maxSilenceMs, mySilenceMs), anElapsedMs)};
			mySilenceMs = someInputs.myIsConsoleActive ? 0U : CountDown(maxSilenceMs, timeLeftMs);
			if (!someInputs.myIsConsoleActive && (timeLeftMs == 0U))
			{
				myFaults.myIsConsoleLost = myFaults.myIsConsoleLost || isMotorOn;
				EndManual();
			}
			// Any other fault, too.
			if (someInputs.myIsEStopPressed || ((myMode != Mode::Raw) && GetObstacle(someInputs, aStatus).has_value()))
			{
				EndManual();
			}
		}
	}

	// Clears the fault that is shown, if someone pressed the button and everything is off.
	void Machine::Clear(bool anIsPressed, const DriveStatus &aStatus, std::uint32_t anElapsedMs)
	{
		myClearTimeLeftMs = CountDown(myClearTimeLeftMs, anElapsedMs);
		if (anIsPressed && myIsReleased && aStatus.myIsConnected && aStatus.myIsDisabled && (myState == GetFaultState()))
		{
			switch (myState)
			{
			case State::EStopped:
				myFaults.myIsEStopped = false;
				break;
			case State::Alarm:
				myClearTimeLeftMs = alarmClearTimeMs;
				if (aStatus.myAlarmCode != 0U)
				{
					myAlarmClearCount = CountUp(myAlarmClearCount);
				}
				break;
			case State::Refused:
				myFaults.myIsRefused = false;
				break;
			case State::Mismatch:
				myFaults.myIsMismatch = false;
				break;
			case State::ConsoleLost:
				myFaults.myIsConsoleLost = false;
				break;
			case State::Interlocked:
			case State::Stopped:
			case State::Holding:
			case State::Running:
			case State::Jogging:
			case State::Stopping:
			case State::Disconnected:
			case State::Setup:
			case State::Synchronizing:
			case State::SyncFailed:
			case State::RestartNeeded:
			case State::Raw:
				// No fault.
				break;
			}
		}
		if ((myClearTimeLeftMs > 0U) && (aStatus.myAlarmCode == 0U))
		{
			myFaults.myIsAlarm = false;
			myClearTimeLeftMs = 0U;
		}
	}

	// The state, if something keeps the motor off. The first one counts.
	std::optional<State> Machine::GetObstacle(const Inputs &someInputs, const DriveStatus &aStatus) const
	{
		const State faultState{GetFaultState()};
		std::optional<State> state{};
		if (someInputs.myIsEStopPressed)
		{
			state = State::EStopped;
		}
		else if (myMode == Mode::Raw)
		{
			state = State::Raw;
		}
		else if (!aStatus.myIsConnected)
		{
			state = State::Disconnected;
		}
		else if (myMode == Mode::SyncFailed)
		{
			state = State::SyncFailed;
		}
		else if (myMode == Mode::Synchronizing)
		{
			state = State::Synchronizing;
		}
		else if (myMode == Mode::Setup)
		{
			state = State::Setup;
		}
		else if (faultState != State::Stopped)
		{
			state = faultState;
		}
		else if (aStatus.myIsRestartNeeded)
		{
			state = State::RestartNeeded;
		}
		else if ((aStatus.myLossCount != myLossCount) || ((myMode == Mode::Normal) && (someInputs.mySelector == SelectorPosition::Unknown)))
		{
			state = State::Interlocked;
		}
		else
		{
			// Nothing.
		}
		return state;
	}

	// Stopped if there is no fault to clear.
	State Machine::GetFaultState() const
	{
		State state{State::Stopped};
		if (myFaults.myIsEStopped)
		{
			state = State::EStopped;
		}
		else if (myFaults.myIsAlarm)
		{
			state = State::Alarm;
		}
		else if (myFaults.myIsRefused)
		{
			state = State::Refused;
		}
		else if (myFaults.myIsMismatch)
		{
			state = State::Mismatch;
		}
		else if (myFaults.myIsConsoleLost)
		{
			state = State::ConsoleLost;
		}
		else
		{
			// None.
		}
		return state;
	}

	void Machine::EndManual()
	{
		myMode = Mode::Normal;
		myState = State::Interlocked;
	}

	// The panel's, or in manual mode the console's.
	Inputs Machine::GetControls(const Inputs &someInputs) const
	{
		Inputs inputs;
		if (myMode == Mode::Normal)
		{
			inputs = someInputs;
			inputs.myIsJogForwardPressed = someInputs.myIsJogForwardPressed && !myIsJogBlocked;
			inputs.myIsJogReversePressed = someInputs.myIsJogReversePressed && !myIsJogBlocked;
			return inputs;
		}
		inputs.myIsEStopPressed = false; // or there would be an obstacle
		if ((myMode == Mode::Manual) && (myManualPercent != 0))
		{
			inputs.mySelector = (myManualPercent < 0) ? SelectorPosition::Reverse : SelectorPosition::Forward;
		}
		return inputs;
	}

	void Machine::UpdateAdvice(bool anIsEStopPressed, bool anIsDisabled)
	{
		myAdvice = Advice::None;
		if (anIsEStopPressed)
		{
			myAdvice = Advice::ReleaseEStop;
		}
		else if (myState == State::Disconnected)
		{
			myAdvice = Advice::CheckCable;
		}
		else if (myState == State::Interlocked)
		{
			myAdvice = Advice::TurnOff;
		}
		else if ((myState != State::Stopped) && (myState == GetFaultState()))
		{
			const Advice next{anIsDisabled ? Advice::PressClear : Advice::Wait};
			myAdvice = myIsReleased ? next : Advice::TurnOff;
		}
		else
		{
			// The operator can go on.
		}
	}

	Target Machine::MakeTarget() const
	{
		Target target;
		target.myAlarmClearCount = myAlarmClearCount;
		target.myIsSyncAllowed = (myMode == Mode::Synchronizing);
		target.myIsRaw = (myState == State::Raw);
		target.myIsPositionHeld = (myState == State::Holding);
		target.myIsEnabled = (myState == State::Running) || (myState == State::Jogging) || (myState == State::Stopping) || (myState == State::Holding);
		if (myState == State::Running)
		{
			target.mySpeed = GetSigned(GetSelectedSpeed(), myIsReversed);
		}
		if (myState == State::Jogging)
		{
			target.mySpeed = GetSigned(GetJogSpeed(), myIsReversed);
		}
		return target;
	}

	// Nothing keeps the motor off.
	void Machine::UpdateActive(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs, bool anIsHoldToggled)
	{
		const Direction runDirection{GetRunDirection(someInputs.mySelector)};
		const Direction jogDirection{GetJogDirection(someInputs)};
		State nextState{myState};

		// After anything that kept the motor off, the panel has to be let go first.
		const bool wasActive{(myState == State::Stopped) || (myState == State::Holding) || (myState == State::Running) || (myState == State::Jogging) || (myState == State::Stopping)};
		if (!wasActive)
		{
			const bool isReleased{(runDirection == Direction::None) && !someInputs.myIsJogForwardPressed && !someInputs.myIsJogReversePressed};
			myState = isReleased ? State::Stopped : State::Interlocked;
			return;
		}

		if (anIsHoldToggled)
		{
			myIsHoldOn = !myIsHoldOn;
		}

		if (runDirection != Direction::None)
		{
			nextState = State::Running;
			myIsReversed = (runDirection == Direction::Reverse);
		}
		else if (jogDirection != Direction::None)
		{
			nextState = State::Jogging;
			myIsReversed = (jogDirection == Direction::Reverse);
		}
		else if (myState == State::Stopping)
		{
			nextState = FinishStop(aStatus, anElapsedMs);
		}
		else if ((myState == State::Running) || (myState == State::Jogging) || ((myState == State::Stopped) && myIsHoldOn))
		{
			// Also from Stopped: the spindle may still be coasting, so brake before holding.
			nextState = State::Stopping;
		}
		else if (!myIsHoldOn)
		{
			nextState = State::Stopped;
		}
		else
		{
			// Keep holding.
		}

		if ((nextState == State::Stopping) && (myState != State::Stopping))
		{
			myStopTimeLeftMs = myConfig.myStopTimeoutMs;
			myStandstillTimeLeftMs = myConfig.myStandstillTimeMs;
		}
		myState = nextState;
	}

	State Machine::FinishStop(const DriveStatus &aStatus, std::uint32_t anElapsedMs)
	{
		// A motor that is changing direction passes zero, so one low reading isn't enough.
		const bool isSlow{(aStatus.mySpeed <= myConfig.myStandstillSpeed) && (aStatus.mySpeed >= -myConfig.myStandstillSpeed)};
		myStandstillTimeLeftMs = isSlow ? CountDown(myStandstillTimeLeftMs, anElapsedMs) : myConfig.myStandstillTimeMs;
		myStopTimeLeftMs = CountDown(myStopTimeLeftMs, anElapsedMs);

		State nextState{State::Stopping};
		if (myStandstillTimeLeftMs == 0U)
		{
			nextState = myIsHoldOn ? State::Holding : State::Stopped;
		}
		else if (myStopTimeLeftMs == 0U)
		{
			// The drive isn't stopping the motor, so don't leave it enabled.
			nextState = State::Stopped;
			myIsHoldOn = false;
		}
		else
		{
			// Still slowing down.
		}
		return nextState;
	}

	void Machine::UpdateEncoder(std::int32_t aStepCount)
	{
		if (myState == State::Jogging)
		{
			myJogPercent = Adjust(myJogPercent, aStepCount, myConfig.myJogPercentStep, myConfig.myMinJogPercent, myConfig.myMaxJogPercent);
		}
		else
		{
			mySpeedPercent = Adjust(mySpeedPercent, aStepCount, myConfig.mySpeedPercentStep, minPercent, maxPercent);
		}
	}

	std::int16_t Machine::GetJogSpeed() const
	{
		const std::int16_t selectedSpeed{GetSelectedSpeed()};
		return std::min(std::max(GetPart(selectedSpeed, myJogPercent), myConfig.myMinJogSpeed), selectedSpeed);
	}
}
