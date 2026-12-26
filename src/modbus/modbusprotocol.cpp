// SPDX-License-Identifier: MIT

#include "modbus/modbusprotocol.hpp"

#include "control/settings.hpp"

#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/modbus/modbus.h>

#include <algorithm>
#include <array>

namespace Spindle
{
	namespace
	{
		constexpr std::uint8_t unitId{1U};			  // Pr181
		constexpr std::uint32_t baudRate{19200U};	  // Pr182=2
		constexpr std::int32_t replyTimeMs{100};	  // a stop waits this long at most
		constexpr std::uint32_t replyTimeUs{100000U};
		constexpr std::uint8_t clearAlarmCode{0x43U};
		constexpr std::uint8_t storeCode{0x41U};
		constexpr std::int16_t off{0};
		constexpr std::int16_t on{1};
		constexpr std::int16_t zeroSpeedClamp{100}; // Pr121 is five decimal digits; 00100 is ZCLAMP

		// Call this after each message. If there was no good reply, this waits until it can't
		// come any more. Otherwise a late reply would be taken for the answer to the next
		// message, that one's for the next again, and so on: nothing would work any more.
		Reply Finish(Reply aReply, k_timepoint_t aReplyDeadline)
		{
			if (aReply == Reply::Missing)
			{
				static_cast<void>(k_sleep(sys_timepoint_timeout(aReplyDeadline)));
			}
			return aReply;
		}

		// Zephyr's client returns 0, the drive's reason to refuse, or a negative error.
		Reply ToReply(std::int32_t aResult)
		{
			const Reply failure{(aResult > 0) ? Reply::Refused : Reply::Missing};
			return (aResult == 0) ? Reply::Done : failure;
		}
	}

	ModbusProtocol::ModbusProtocol(const char *anInterfaceName) noexcept
		: DriveProtocol{}, myInterfaceName{anInterfaceName}
	{
	}

	bool ModbusProtocol::Open()
	{
		modbus_iface_param param{};
		param.mode = MODBUS_MODE_RTU;
		param.rx_timeout = replyTimeUs;
		param.serial.baud = baudRate;
		param.serial.parity = UART_CFG_PARITY_EVEN; // Pr183=1. Zephyr then uses 1 stop bit.

		myInterface = modbus_iface_get_by_name(myInterfaceName);
		return (myInterface >= 0) && (modbus_init_client(myInterface, param) == 0);
	}

	Reply ModbusProtocol::SetEnabled(bool anIsEnabled) { return WriteParameter(enabledParameter, anIsEnabled ? on : off); }
	Reply ModbusProtocol::SetSpeed(std::int16_t aSpeed) { return WriteParameter(speedParameter, aSpeed); }
	Reply ModbusProtocol::SetPositionHeld(bool anIsHeld) { return WriteParameter(forcedInputsParameter, anIsHeld ? zeroSpeedClamp : off); }
	Reply ModbusProtocol::ClearAlarm() { return Send(clearAlarmCode); }
	Reply ModbusProtocol::StoreParameters() { return Send(storeCode); }

	std::optional<std::int16_t> ModbusProtocol::ReadSpeed()
	{
		constexpr std::uint16_t count{1U};
		std::uint16_t value{0U};
		const k_timepoint_t deadline{sys_timepoint_calc(K_MSEC(replyTimeMs))};
		if (Finish(ToReply(static_cast<std::int32_t>(modbus_read_input_regs(myInterface, unitId, static_cast<std::uint16_t>(Status::Speed), &value, count))), deadline) != Reply::Done)
		{
			return std::nullopt;
		}
		return static_cast<std::int16_t>(value);
	}

	std::optional<std::uint16_t> ModbusProtocol::ReadAlarmCode()
	{
		// Reads one value too many, so that the reply's length differs from ReadSpeed's.
		// Otherwise a late reply to one could be taken for the other.
		constexpr std::uint16_t count{2U};
		std::array<std::uint16_t, count> values{};
		const k_timepoint_t deadline{sys_timepoint_calc(K_MSEC(replyTimeMs))};
		if (Finish(ToReply(static_cast<std::int32_t>(modbus_read_input_regs(myInterface, unitId, static_cast<std::uint16_t>(Status::AlarmCode), values.data(), count))), deadline) != Reply::Done)
		{
			return std::nullopt;
		}
		return values[0];
	}

	Reply ModbusProtocol::ReadParameter(std::uint16_t aParameter, std::int16_t &aValue)
	{
		constexpr std::uint16_t count{1U};
		std::uint16_t value{0U};
		const k_timepoint_t deadline{sys_timepoint_calc(K_MSEC(replyTimeMs))};
		const Reply reply{Finish(ToReply(static_cast<std::int32_t>(modbus_read_holding_regs(myInterface, unitId, aParameter, &value, count))), deadline)};
		if (reply == Reply::Done)
		{
			aValue = static_cast<std::int16_t>(value);
		}
		return reply;
	}

	Reply ModbusProtocol::WriteParameter(std::uint16_t aParameter, std::int16_t aValue)
	{
		const k_timepoint_t deadline{sys_timepoint_calc(K_MSEC(replyTimeMs))};
		return Finish(ToReply(static_cast<std::int32_t>(modbus_write_holding_reg(myInterface, unitId, aParameter, static_cast<std::uint16_t>(aValue)))), deadline);
	}

	bool ModbusProtocol::Exchange(Message &aMessage)
	{
		// Zephyr adds and checks the CRC, but accepts any reply.
		constexpr std::uint32_t refusalBit{0x80U};
		const std::uint32_t code{static_cast<std::uint32_t>(aMessage.myCode)};
		modbus_adu message{};
		message.unit_id = unitId;
		message.fc = aMessage.myCode;
		message.length = static_cast<std::uint16_t>(aMessage.myLength);
		static_cast<void>(std::copy_n(aMessage.myData.begin(), aMessage.myData.size(), &message.data[0]));
		const k_timepoint_t deadline{sys_timepoint_calc(K_MSEC(replyTimeMs))};
		const bool isAnswered{modbus_raw_backend_txn(myInterface, &message) == 0};
		const std::uint32_t replyUnit{static_cast<std::uint32_t>(message.unit_id)};
		const std::uint32_t replyCode{static_cast<std::uint32_t>(message.fc)};
		const std::size_t replyLength{static_cast<std::size_t>(message.length)};
		const bool isValid{isAnswered && (replyUnit == static_cast<std::uint32_t>(unitId)) &&
						   ((replyCode == code) || (replyCode == (code + refusalBit))) && (replyLength <= Message::maxLength)};
		if (isValid)
		{
			aMessage.myCode = message.fc;
			aMessage.myLength = static_cast<std::uint8_t>(replyLength);
			static_cast<void>(std::copy_n(&message.data[0], aMessage.myData.size(), aMessage.myData.begin()));
		}
		return Finish(isValid ? Reply::Done : Reply::Missing, deadline) == Reply::Done;
	}

	Reply ModbusProtocol::Send(std::uint8_t aCode)
	{
		Message message;
		message.myCode = aCode;
		if (!Exchange(message))
		{
			return Reply::Missing;
		}
		return (static_cast<std::uint32_t>(message.myCode) == static_cast<std::uint32_t>(aCode)) ? Reply::Done : Reply::Refused;
	}
}
