// SPDX-License-Identifier: MIT

#ifndef MACHINE_MACHINE_HPP
#define MACHINE_MACHINE_HPP

// The panel's decisions: what the drive should be doing, given the operator's
// inputs and the drive's status. No Zephyr and no hardware, so it can be tested
// on its own. Keep this code within C++17, which MISRA C++:2023 is written for.
//
// Speeds are the motor's, in r/min and signed: negative is reverse. The operator selects
// a percentage of the maximum speed that is set in the drive.

#include <cstdint>
#include <optional>
#include <string_view>

namespace Spindle
{
	enum class SelectorPosition : std::uint8_t
	{
		Off,
		Forward,
		Reverse,
		Unknown // the contacts contradict each other: a wiring fault
	};

	enum class State : std::uint8_t
	{
		Interlocked, // disabled until the selector is Off and the jog buttons are released
		Stopped,	 // disabled, the spindle turns freely
		Holding,	 // stopped, the drive holds the position
		Running,
		Jogging,
		Stopping, // slowing down under control
		EStopped,
		Alarm,		   // the drive has one
		Disconnected,  // the drive doesn't answer
		Mismatch,	   // someone else changed what the panel had set in the drive
		Refused,	   // the drive answers, but doesn't do what it is told
		ConsoleLost,   // the console started the motor, and then fell silent
		Setup,		   // locked while someone changes settings
		Synchronizing, // locked while the drive gets new parameters
		SyncFailed,	   // the drive has only some of them
		RestartNeeded, // the drive has to be switched off and on for its new parameters
		Raw			   // someone sends the drive messages by hand, so the motor may be running
	};

	// What the operator has to do next.
	enum class Advice : std::uint8_t
	{
		None,
		ReleaseEStop,
		CheckCable,
		TurnOff, // the switch, and let go of the jog buttons
		Wait,	 // until the drive has confirmed that it is disabled
		PressClear
	};

	// Such as "running". Ends in a 0.
	[[nodiscard]] std::string_view GetName(State aState);

	// The motor isn't running, slowing down or holding, and nobody starts it by hand.
	[[nodiscard]] bool IsIdle(State aState);

	// All limits and defaults.
	struct Config
	{
		std::uint32_t myStandstillTimeMs{100}; // how long the motor must be slow to count as stopped
		std::uint32_t myStopTimeoutMs{5000};   // then the drive is disabled, even if still turning
		std::int16_t mySpeedPercentStep{1};	   // per encoder step
		std::int16_t myMinJogPercent{5};
		std::int16_t myMaxJogPercent{100};
		std::int16_t myDefaultJogPercent{10};
		std::int16_t myJogPercentStep{5};	// per encoder step
		std::int16_t myMinJogSpeed{10};		// unless the selected speed is lower
		std::int16_t myStandstillSpeed{10}; // at or below this, the motor is slow
	};

	[[nodiscard]] bool IsValid(const Config &aConfig);

	// Debounced inputs. The defaults are the safe ones.
	struct Inputs
	{
		std::int32_t myEncoderSteps{0}; // since the last update
		SelectorPosition mySelector{SelectorPosition::Off};
		bool myIsEStopPressed{true};
		bool myIsJogForwardPressed{false};
		bool myIsJogReversePressed{false};
		bool myIsAlarmClearPressed{false};
		bool myIsHoldPressed{false};
		bool myIsNextGearPressed{false}; // only for the readouts
		bool myIsPreviousGearPressed{false};
		bool myIsConsoleActive{false}; // someone is typing there
	};

	// How far the drive is with its new parameters.
	enum class SyncState : std::uint8_t
	{
		None,
		Working,
		Done,
		Failed
	};

	// What the drive is doing.
	struct DriveStatus
	{
		// Totals, so that none is missed.
		std::uint32_t myLossCount{0U};	   // of the connection
		std::uint32_t myMismatchCount{0U}; // it wasn't set as the panel had set it
		std::uint32_t myRefusalCount{0U};  // it kept refusing a command
		std::int16_t mySpeed{0};
		std::uint16_t myAlarmCode{0U};	   // 0: no alarm
		std::int16_t myMaxSpeed{0};		   // as set in the drive
		std::uint16_t mySyncParameter{0U}; // the one that failed
		SyncState mySync{SyncState::None};
		bool myIsConnected{false};
		bool myIsDisabled{false}; // it has confirmed that the motor is off
		bool myIsRestartNeeded{false};
	};

	// What the drive should be doing. Only the latest one counts.
	struct Target
	{
		std::uint32_t myAlarmClearCount{0U}; // a total: clear the alarm once for each
		std::int16_t mySpeed{0};
		bool myIsEnabled{false};
		bool myIsPositionHeld{false};
		bool myIsSyncAllowed{false}; // new parameters may be written
		bool myIsRaw{false};		 // send nothing, except someone's own messages
	};

	class Machine
	{
	public:
		// The panel may count the e-stop as pressed for this long after power-up.
		static constexpr std::uint32_t startTimeMs{500U};
		// Setup ends after this long, unless it is started again.
		static constexpr std::uint32_t setupTimeMs{60000U};
		// Without a sign of life from the console, manual mode ends after this long.
		static constexpr std::uint32_t motorOnSilenceMs{30000U};
		static constexpr std::uint32_t motorOffSilenceMs{300000U};
		// The drive has this long to clear its alarm after someone pressed the button.
		static constexpr std::uint32_t alarmClearTimeMs{2000U};

		// Uses the defaults if the config isn't valid.
		explicit Machine(const Config &aConfig);

		// From what the operator does and what the drive is doing, to what the drive should
		// be doing. Call at a regular interval, also when nothing has changed.
		[[nodiscard]] Target Decide(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs);

		// While locked, the panel does nothing, except the e-stop. Afterwards the switch must
		// be at Off first. These return whether it is locked in that way now.
		[[nodiscard]] bool StartSetup();
		void ExtendSetup(); // as if it had just started
		void StopSetup();
		[[nodiscard]] bool IsSetup() const;
		// Ends when the drive is done. If it fails, only another try ends that.
		[[nodiscard]] bool StartSynchronizing();
		// Gives up after a failure. Returns false if there was none.
		[[nodiscard]] bool StopSynchronizing();
		[[nodiscard]] bool IsSynchronizing() const;

		// Manual mode: the console has the controls instead of the panel. Raw: the drive is
		// left alone, so that someone can send messages by hand. The e-stop ends both.
		[[nodiscard]] bool StartManual(bool anIsRaw);
		void StopManual();
		[[nodiscard]] bool IsManual() const;
		// The speed in percent, negative for reverse, 0 to stop. Returns false if it can't.
		[[nodiscard]] bool Run(std::int16_t aSpeedPercent);

		[[nodiscard]] State GetState() const;
		[[nodiscard]] std::uint16_t GetDetail() const; // the drive's alarm code, or the parameter that failed
		[[nodiscard]] Advice GetAdvice() const;
		[[nodiscard]] std::int16_t GetSpeedPercent() const; // of the drive's maximum speed
		[[nodiscard]] std::int16_t GetSelectedSpeed() const;
		[[nodiscard]] std::int16_t GetJogPercent() const;
		[[nodiscard]] bool IsHoldOn() const;
		[[nodiscard]] bool IsReversed() const; // the direction of the last run or jog

	private:
		enum class Mode : std::uint8_t
		{
			Normal,
			Setup,
			Synchronizing,
			SyncFailed,
			Manual,
			LeavingManual, // slowing down
			Raw
		};

		// These last until someone clears them.
		struct Faults
		{
			bool myIsEStopped{false};
			bool myIsAlarm{false};
			bool myIsRefused{false};
			bool myIsMismatch{false};
			bool myIsConsoleLost{false};
		};

		void NoteFaults(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs);
		void Clear(bool anIsPressed, const DriveStatus &aStatus, std::uint32_t anElapsedMs);
		void UpdateMode(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs);
		[[nodiscard]] std::optional<State> GetObstacle(const Inputs &someInputs, const DriveStatus &aStatus) const;
		[[nodiscard]] State GetFaultState() const;
		void EndManual();
		[[nodiscard]] Inputs GetControls(const Inputs &someInputs) const;
		void UpdateActive(const Inputs &someInputs, const DriveStatus &aStatus, std::uint32_t anElapsedMs, bool anIsHoldToggled);
		[[nodiscard]] State FinishStop(const DriveStatus &aStatus, std::uint32_t anElapsedMs);
		void UpdateEncoder(std::int32_t aStepCount);
		[[nodiscard]] std::int16_t GetJogSpeed() const;
		void UpdateAdvice(bool anIsEStopPressed, bool anIsDisabled);
		[[nodiscard]] Target MakeTarget() const;

		Config myConfig;
		std::uint32_t myStopTimeLeftMs{0U};
		std::uint32_t myStandstillTimeLeftMs{0U};
		std::uint32_t myStartTimeLeftMs{startTimeMs};
		std::uint32_t mySetupTimeLeftMs{0U};
		std::uint32_t mySilenceMs{0U};
		std::uint32_t myClearTimeLeftMs{0U};
		std::uint32_t myAlarmClearCount{0U};
		// What the drive had counted.
		std::uint32_t myLossCount{0U};
		std::uint32_t myMismatchCount{0U};
		std::uint32_t myRefusalCount{0U};
		std::int16_t myMaxSpeed{0};
		std::int16_t mySpeedPercent{0};
		std::int16_t myManualPercent{0};
		std::int16_t myJogPercent;
		std::uint16_t myAlarmCode{0U};
		std::uint16_t mySyncParameter{0U};
		Faults myFaults{};
		State myState{State::Interlocked};
		Advice myAdvice{Advice::None};
		Mode myMode{Mode::Normal};
		bool myIsReleased{false}; // the switch is at Off and no jog button is pressed
		bool myIsJogBlocked{false}; // by alarm clear, until the jog buttons are released
		bool myIsReversed{false};
		bool myIsHoldOn{false};
		// Buttons already pressed at power-up don't count as presses.
		bool myWasHoldPressed{true};
		bool myWasAlarmClearPressed{true};
	};
}

#endif
