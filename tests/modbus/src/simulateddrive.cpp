// SPDX-License-Identifier: MIT

#include "simulateddrive.hpp"

#include <zephyr/drivers/uart.h>
#include <zephyr/modbus/modbus.h>
#include <zephyr/ztest.h>

#include <algorithm>
#include <cerrno>

SimulatedDrive theDrive;

namespace
{
	constexpr std::uint8_t unitId{1};

	int ReadStatus(std::uint16_t anAddress, std::uint16_t *aValue)
	{
		int result{0};
		switch (anAddress)
		{
		case 0x0000:
			*aValue = static_cast<std::uint16_t>(theDrive.mySpeed);
			break;
		case 0x001A:
			*aValue = theDrive.myAlarmCode;
			break;
		case 0x001B:
			*aValue = static_cast<std::uint16_t>(theDrive.mySpeed * 10);
			break;
		default:
			result = -ENOTSUP;
			break;
		}
		return theDrive.myIsRefusing ? -ENOTSUP : result;
	}

	int ReadParameter(std::uint16_t anAddress, std::uint16_t *aValue)
	{
		if (theDrive.myIsRefusing || (anAddress >= theDrive.myParameters.size()))
		{
			return -ENOTSUP;
		}
		*aValue = theDrive.myParameters[anAddress];
		return 0;
	}

	int WriteParameter(std::uint16_t anAddress, std::uint16_t aValue)
	{
		if (theDrive.myIsRefusing || (anAddress >= theDrive.myParameters.size()))
		{
			return -ENOTSUP;
		}
		theDrive.myParameters[anAddress] = aValue;
		return 0;
	}

	bool Store(const int, const modbus_adu *const, modbus_adu *const aReply, std::uint8_t *const anExceptionCode, void *const)
	{
		if (theDrive.myIsRefusing)
		{
			*anExceptionCode = MODBUS_EXC_SERVER_DEVICE_FAILURE;
		}
		else
		{
			++theDrive.myStoreCount;
		}
		aReply->length = 0;
		aReply->unit_id = unitId;
		return true;
	}

	bool ClearAlarm(const int, const modbus_adu *const aRequest, modbus_adu *const aReply, std::uint8_t *const anExceptionCode, void *const)
	{
		if (aRequest->length != 0U)
		{
			*anExceptionCode = MODBUS_EXC_ILLEGAL_DATA_VAL;
		}
		else if (theDrive.myIsRefusing)
		{
			*anExceptionCode = MODBUS_EXC_SERVER_DEVICE_FAILURE;
		}
		else
		{
			theDrive.myAlarmCode = 0;
		}
		aReply->length = 0;
		aReply->unit_id = theDrive.myReplyUnit;
		return true;
	}

	modbus_user_callbacks callbacks{};
	MODBUS_CUSTOM_FC_DEFINE(clear_alarm, ClearAlarm, 0x43, nullptr);
	MODBUS_CUSTOM_FC_DEFINE(store, Store, 0x41, nullptr);
}

void SimulatedDrive::Start()
{
	callbacks.input_reg_rd = ReadStatus;
	callbacks.holding_reg_rd = ReadParameter;
	callbacks.holding_reg_wr = WriteParameter;

	modbus_iface_param param{};
	param.mode = MODBUS_MODE_RTU;
	param.server.user_cb = &callbacks;
	param.server.unit_id = unitId;
	param.serial.baud = 19200;
	param.serial.parity = UART_CFG_PARITY_EVEN;

	const int interface{modbus_iface_get_by_name(DEVICE_DT_NAME(DT_NODELABEL(drive_modbus)))};
	zassert_ok(modbus_init_server(interface, param));
	zassert_ok(modbus_register_user_fc(interface, &modbus_cfg_clear_alarm));
	zassert_ok(modbus_register_user_fc(interface, &modbus_cfg_store));
}

void SimulatedDrive::Reset()
{
	*this = SimulatedDrive{};
	myParameters[75] = 5000;
}

void SimulatedDrive::Turn(std::int16_t aSpeedChange)
{
	const bool isEnabled{myParameters[98] == 1U};
	const int target{isEnabled ? static_cast<std::int16_t>(myParameters[137]) : 0};
	const int change{isEnabled ? aSpeedChange : 1};
	mySpeed = static_cast<std::int16_t>(std::clamp(target, mySpeed - change, mySpeed + change));
}
