// SPDX-License-Identifier: MIT

#ifndef CONTROL_DRIVEPROTOCOL_HPP
#define CONTROL_DRIVEPROTOCOL_HPP

#include "control/message.hpp"

#include <cstdint>
#include <optional>

namespace Spindle
{
	enum class Reply : std::uint8_t
	{
		Done,
		Refused,
		Missing // or wrong. The drive may or may not have done it: the reply can get lost too.
	};

	// What can be said to the servo drive. Each call is one message, and waits for the reply.
	class DriveProtocol
	{
	public:
		DriveProtocol() = default;
		DriveProtocol(const DriveProtocol &) = delete;
		DriveProtocol(DriveProtocol &&) = delete;
		DriveProtocol &operator=(const DriveProtocol &) = delete;
		DriveProtocol &operator=(DriveProtocol &&) = delete;

		// Returns false if there is no way to reach the drive yet. Nothing else works until
		// this has returned true once.
		[[nodiscard]] virtual bool Open() = 0;

		[[nodiscard]] virtual Reply SetEnabled(bool anIsEnabled) = 0;
		[[nodiscard]] virtual Reply SetSpeed(std::int16_t aSpeed) = 0;
		[[nodiscard]] virtual Reply SetPositionHeld(bool anIsHeld) = 0;
		[[nodiscard]] virtual Reply ClearAlarm() = 0;
		[[nodiscard]] virtual std::optional<std::int16_t> ReadSpeed() = 0;
		[[nodiscard]] virtual std::optional<std::uint16_t> ReadAlarmCode() = 0;

		// Parameters last until the drive loses its power, unless they are stored. Storing
		// takes the drive a few seconds.
		[[nodiscard]] virtual Reply ReadParameter(std::uint16_t aParameter, std::int16_t &aValue) = 0;
		[[nodiscard]] virtual Reply WriteParameter(std::uint16_t aParameter, std::int16_t aValue) = 0;
		[[nodiscard]] virtual Reply StoreParameters() = 0;

		// Sends any message as it is, and replaces it by the drive's reply, which may be a
		// refusal. Returns false if there was no usable reply.
		[[nodiscard]] virtual bool Exchange(Message &aMessage) = 0;

	protected:
		~DriveProtocol() = default; // never deleted through this class
	};
}

#endif
