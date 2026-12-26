// SPDX-License-Identifier: MIT

#ifndef CONTROL_DRIVE_HPP
#define CONTROL_DRIVE_HPP

// Gets the servo drive to do what it should, and keeps an eye on it. It compares the target
// with what the drive has confirmed, and sends what is missing until they are the same. No
// Zephyr and no hardware.

#include "control/changes.hpp"
#include "control/driveprotocol.hpp"
#include "control/message.hpp"
#include "machine/machine.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace Spindle
{
	class Drive
	{
	public:
		// A target that is older than this doesn't count any more: the drive is disabled.
		static constexpr std::uint32_t maxTargetAgeMs{200U};
		// The drive needs this long to store its parameters. It gets no messages meanwhile.
		static constexpr std::uint32_t storeTimeMs{5000U};

		// The protocol must outlive the drive.
		explicit Drive(DriveProtocol &aProtocol);

		void SetTarget(const Target &aTarget);

		// Sends one message at most, so that a stop never waits for more than the one on its
		// way. Every second status read makes way for a message that someone wants to send by
		// hand: then this returns true, and Exchange may be called once.
		[[nodiscard]] bool Step(std::uint32_t anElapsedMs, bool anIsMessageWaiting);
		[[nodiscard]] bool Exchange(Message &aMessage);

		[[nodiscard]] DriveStatus GetStatus() const;
		[[nodiscard]] bool IsRaw() const;

		// Gives the drive new parameters, once the target allows it. If they aren't pending,
		// this only looks out for the restart that they need.
		void Synchronize(const Changes &someChanges);
		// Someone says that the drive has restarted.
		void AcceptRestart();

	private:
		enum class State : std::uint8_t
		{
			Failed,		// disabling the drive, until it confirms that
			Connecting, // reading what we need to know
			Ready		// following the target
		};

		enum class Write : std::uint8_t
		{
			None,
			Disable,
			Release,
			Speed,
			Enable,
			Hold
		};

		enum class Read : std::uint8_t
		{
			Speed,
			AlarmCode,
			MaxSpeed,
			Enabled,
			SetSpeed,
			Marker
		};

		// Of the new parameters.
		enum class Phase : std::uint8_t
		{
			Idle,
			FindMarker, // undo our own change to it, or that would be stored
			ResetMarker,
			Compare,
			Change,
			Check, // read it back
			Store,
			Mark
		};

		void AgeTarget(std::uint32_t anElapsedMs);
		[[nodiscard]] Target GetAllowedTarget() const;
		[[nodiscard]] Write GetNextWrite(const Target &aTarget) const;
		void Send(Write aWrite, const Target &aTarget);
		void ReadNext();
		[[nodiscard]] Read TakeNextCheck();
		void NoteMismatch();
		[[nodiscard]] bool IsConnected() const;
		[[nodiscard]] bool MaySync(const Target &aTarget) const;
		[[nodiscard]] std::optional<std::int16_t> ReadValue(std::uint16_t aParameter);
		void NoteWrite(Reply aReply);
		void NoteRead(bool anIsAnswered);
		void Lose();
		void Fail();
		void Forget();
		void UpdateState();
		void HideMarker(std::uint32_t aFirst, Message &aReply) const;
		void ClearAlarm();

		void StepSync();
		void FindMarker();
		void ResetMarker();
		void Compare();
		void Change();
		void Check();
		void Store();
		void Mark();
		void SkipMarker();
		[[nodiscard]] bool IsChangeLeft() const;
		void NextParameter();
		void EndPass();
		void StartPass();
		void NoteTry(Reply aReply, std::uint16_t aParameter);

		DriveProtocol *myProtocol;
		Changes myChanges;
		Target myTarget;
		std::uint32_t myTargetAgeMs{0U};
		std::uint32_t myStoreTimeLeftMs{0U};
		std::uint32_t myMissedWriteCount{0U};
		std::uint32_t myRefusedWriteCount{0U};
		std::uint32_t myMissedReadCount{0U};
		std::uint32_t myLossCount{0U};
		std::uint32_t myMismatchCount{0U};
		std::uint32_t myRefusalCount{0U};
		std::uint32_t myTryCount{0U};
		std::uint16_t myFailedParameter{0U};
		std::uint8_t myChangeIndex{0U};

		// The last values that the drive reported. Empty: not known.
		std::optional<std::int16_t> myReportedSpeed{};
		std::optional<std::uint16_t> myReportedAlarmCode{};
		std::optional<std::int16_t> myReportedMaxSpeed{};

		// What the drive has confirmed. Empty: not known, so it has to be sent.
		std::optional<std::int16_t> myConfirmedSpeed{};
		std::optional<bool> myConfirmedEnabled{};
		std::optional<bool> myConfirmedHeld{};

		State myState{State::Failed};
		Read myNextRead{Read::Speed};
		Read myNextCheck{Read::MaxSpeed};
		Phase myPhase{Phase::Idle};
		SyncState mySync{SyncState::None};
		bool myWasWrite{false};
		bool myWasYielded{false};
		bool myIsRaw{false};
		bool myIsOffNeeded{false}; // until a target has the drive disabled
		bool myIsAlarmClearPending{false};
		bool myIsStoreNeeded{false};
		bool myIsMarkerSet{false};	 // the drive has another value than the stored one
		bool myIsMarkerChanged{false}; // someone chose a new value for it
		bool myIsRestartNeeded{false};
	};
}

#endif
