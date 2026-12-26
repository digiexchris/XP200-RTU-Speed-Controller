// SPDX-License-Identifier: MIT

#ifndef MODBUS_MODBUSPROTOCOL_HPP
#define MODBUS_MODBUSPROTOCOL_HPP

#include "control/driveprotocol.hpp"
#include "control/message.hpp"

#include <cstdint>
#include <optional>

namespace Spindle
{
	// The XP200 over Modbus RTU. Chapter 9 of its manual describes the messages.
	// Only one thread may use it.
	class ModbusProtocol final : public DriveProtocol
	{
	public:
		// The name of a Zephyr Modbus interface: DEVICE_DT_NAME of its devicetree node. It
		// must exist for as long as this does.
		explicit ModbusProtocol(const char *anInterfaceName) noexcept;

		[[nodiscard]] bool Open() override;
		[[nodiscard]] Reply SetEnabled(bool anIsEnabled) override;
		[[nodiscard]] Reply SetSpeed(std::int16_t aSpeed) override;
		[[nodiscard]] Reply SetPositionHeld(bool anIsHeld) override;
		[[nodiscard]] Reply ClearAlarm() override;
		[[nodiscard]] std::optional<std::int16_t> ReadSpeed() override;
		[[nodiscard]] std::optional<std::uint16_t> ReadAlarmCode() override;
		[[nodiscard]] Reply ReadParameter(std::uint16_t aParameter, std::int16_t &aValue) override;
		[[nodiscard]] Reply WriteParameter(std::uint16_t aParameter, std::int16_t aValue) override;
		[[nodiscard]] Reply StoreParameters() override;
		[[nodiscard]] bool Exchange(Message &aMessage) override;

	private:
		enum class Status : std::uint16_t
		{
			Speed = 0x0000,
			AlarmCode = 0x001A
		};

		// Without any data, for which Zephyr has no function.
		[[nodiscard]] Reply Send(std::uint8_t aCode);

		const char *myInterfaceName;
		int myInterface{-1};
	};
}

#endif
