// SPDX-License-Identifier: MIT

#include <zephyr/drivers/uart.h>
#include <zephyr/ztest.h>

#include "control/drive.hpp"
#include "link.h"
#include "machine/machine.hpp"
#include "modbus/modbusprotocol.hpp"
#include "simulateddrive.hpp"

#include <initializer_list>

using Spindle::Config;
using Spindle::Drive;
using Spindle::Inputs;
using Spindle::Machine;
using Spindle::ModbusProtocol;
using Spindle::Reply;
using Spindle::SelectorPosition;
using Spindle::State;

namespace
{
	ModbusProtocol protocol{DEVICE_DT_NAME(DT_NODELABEL(panel_modbus))};

	void *Setup()
	{
		theDrive.Start();
		zassert_true(protocol.Open());
		return nullptr;
	}

	void Before(void *)
	{
		// Let a late reply from the last test pass.
		link_state = Link{};
		k_msleep(20);
		link_state = Link{};
		theDrive.Reset();
	}

	// The message without its two CRC bytes, which Zephyr adds and the server checks.
	void AssertSent(std::initializer_list<std::uint8_t> someBytes)
	{
		zassert_equal(link_state.sentCount, someBytes.size() + 2U, "sent %zu bytes", link_state.sentCount);
		zassert_mem_equal(link_state.sent, someBytes.begin(), someBytes.size());
	}
}

ZTEST_SUITE(messages, nullptr, Setup, Before, nullptr, nullptr);
ZTEST_SUITE(system, nullptr, nullptr, Before, nullptr, nullptr);

// Messages, compared with chapter 9 of the manual

ZTEST(messages, test_serial_settings)
{
	uart_config config{};
	zassert_ok(uart_config_get(DEVICE_DT_GET(DT_NODELABEL(panel_uart)), &config));
	zassert_equal(config.baudrate, 19200U);
	zassert_equal(config.data_bits, UART_CFG_DATA_BITS_8);
	zassert_equal(config.parity, UART_CFG_PARITY_EVEN);
	zassert_equal(config.stop_bits, UART_CFG_STOP_BITS_1);
}

ZTEST(messages, test_enable_and_disable)
{
	zassert_equal(protocol.SetEnabled(true), Reply::Done);
	AssertSent({0x01, 0x06, 0x00, 0x62, 0x00, 0x01});
	zassert_equal(theDrive.myParameters[98], 1);

	link_state.sentCount = 0;
	zassert_equal(protocol.SetEnabled(false), Reply::Done);
	AssertSent({0x01, 0x06, 0x00, 0x62, 0x00, 0x00});
	zassert_equal(theDrive.myParameters[98], 0);
}

ZTEST(messages, test_speed)
{
	zassert_equal(protocol.SetSpeed(3500), Reply::Done);
	AssertSent({0x01, 0x06, 0x00, 0x89, 0x0D, 0xAC});

	link_state.sentCount = 0;
	zassert_equal(protocol.SetSpeed(-3500), Reply::Done);
	AssertSent({0x01, 0x06, 0x00, 0x89, 0xF2, 0x54});
}

ZTEST(messages, test_position_hold)
{
	zassert_equal(protocol.SetPositionHeld(true), Reply::Done);
	AssertSent({0x01, 0x06, 0x00, 0x79, 0x00, 0x64});

	link_state.sentCount = 0;
	zassert_equal(protocol.SetPositionHeld(false), Reply::Done);
	AssertSent({0x01, 0x06, 0x00, 0x79, 0x00, 0x00});
}

ZTEST(messages, test_read_speed)
{
	theDrive.mySpeed = -1234;
	zassert_equal(protocol.ReadSpeed().value_or(0), -1234);
	AssertSent({0x01, 0x04, 0x00, 0x00, 0x00, 0x01});
}

ZTEST(messages, test_read_alarm_code)
{
	theDrive.mySpeed = 3500;
	theDrive.myAlarmCode = 13;
	zassert_equal(protocol.ReadAlarmCode().value_or(0U), 13);
	AssertSent({0x01, 0x04, 0x00, 0x1A, 0x00, 0x02});
}

ZTEST(messages, test_parameters)
{
	theDrive.myParameters[137] = static_cast<std::uint16_t>(-3500);
	std::int16_t value{0};
	zassert_equal(protocol.ReadParameter(137U, value), Reply::Done);
	zassert_equal(value, -3500);
	AssertSent({0x01, 0x03, 0x00, 0x89, 0x00, 0x01});

	link_state.sentCount = 0;
	zassert_equal(protocol.WriteParameter(66U, -300), Reply::Done);
	AssertSent({0x01, 0x06, 0x00, 0x42, 0xFE, 0xD4});
	zassert_equal(static_cast<std::int16_t>(theDrive.myParameters[66]), -300);
}

ZTEST(messages, test_store)
{
	zassert_equal(protocol.StoreParameters(), Reply::Done);
	AssertSent({0x01, 0x41});
	zassert_equal(theDrive.myStoreCount, 1U);
}

ZTEST(messages, test_refusal_is_not_waited_out)
{
	theDrive.myIsRefusing = true;
	const std::int64_t start{k_uptime_get()};
	zassert_equal(protocol.SetEnabled(false), Reply::Refused);
	zassert_true((k_uptime_get() - start) < 60);
}

ZTEST(messages, test_exchange)
{
	theDrive.mySpeed = 0x1234;
	Spindle::Message message{{0x00, 0x00, 0x00, 0x01}, 4U, 0x04U};
	zassert_true(protocol.Exchange(message));
	AssertSent({0x01, 0x04, 0x00, 0x00, 0x00, 0x01});
	zassert_equal(message.myCode, 0x04);
	zassert_equal(message.myLength, 3);
	zassert_equal(message.myData[0], 2);
	zassert_equal(message.myData[1], 0x12);
	zassert_equal(message.myData[2], 0x34);
}

ZTEST(messages, test_exchange_passes_a_refusal_on)
{
	theDrive.myIsRefusing = true;
	Spindle::Message message{{}, 0U, 0x43U};
	zassert_true(protocol.Exchange(message));
	zassert_equal(message.myCode, 0xC3);
	zassert_equal(message.myLength, 1);
}

ZTEST(messages, test_exchange_with_the_wrong_unit)
{
	theDrive.myReplyUnit = 2;
	Spindle::Message message{{}, 0U, 0x43U};
	zassert_false(protocol.Exchange(message));
}

ZTEST(messages, test_clear_alarm)
{
	theDrive.myAlarmCode = 13;
	zassert_equal(protocol.ClearAlarm(), Reply::Done);
	AssertSent({0x01, 0x43});
	zassert_equal(theDrive.myAlarmCode, 0);
}

ZTEST(messages, test_refusals)
{
	theDrive.myIsRefusing = true;
	zassert_equal(protocol.SetEnabled(true), Reply::Refused);
	zassert_equal(protocol.SetSpeed(100), Reply::Refused);
	zassert_equal(protocol.SetPositionHeld(true), Reply::Refused);
	zassert_equal(protocol.ClearAlarm(), Reply::Refused);
	zassert_false(protocol.ReadSpeed().has_value());
	zassert_false(protocol.ReadAlarmCode().has_value());
	std::int16_t value{77};
	zassert_equal(protocol.ReadParameter(75U, value), Reply::Refused);
	zassert_equal(value, 77);
	zassert_equal(protocol.WriteParameter(60U, 1), Reply::Refused);
	zassert_equal(protocol.StoreParameters(), Reply::Refused);
}

ZTEST(messages, test_clear_alarm_reply_from_another_unit)
{
	theDrive.myReplyUnit = 2;
	zassert_equal(protocol.ClearAlarm(), Reply::Missing);
}

ZTEST(messages, test_corrupt_replies)
{
	link_state.isReplyCorrupt = true;
	zassert_equal(protocol.SetEnabled(false), Reply::Missing);
	zassert_equal(protocol.ClearAlarm(), Reply::Missing);
	zassert_false(protocol.ReadSpeed().has_value());
}

ZTEST(messages, test_no_reply_takes_100_ms)
{
	link_state.isCut = true;
	const std::int64_t start{k_uptime_get()};
	zassert_equal(protocol.SetEnabled(false), Reply::Missing);
	const std::int64_t duration{k_uptime_get() - start};
	zassert_between_inclusive(duration, 90, 130, "%d ms", static_cast<int>(duration));

	zassert_equal(protocol.ClearAlarm(), Reply::Missing);
	link_state.isCut = false;
	zassert_equal(protocol.SetEnabled(false), Reply::Done, "works again");
}

// So that the right reply, if it is still on its way, can't be taken for the next one's.
ZTEST(messages, test_wrong_reply_is_waited_out)
{
	link_state.isReplyCorrupt = true;
	std::int64_t start{k_uptime_get()};
	zassert_equal(protocol.SetEnabled(false), Reply::Missing);
	zassert_between_inclusive(k_uptime_get() - start, 100, 130);

	start = k_uptime_get();
	zassert_false(protocol.ReadSpeed().has_value());
	zassert_between_inclusive(k_uptime_get() - start, 100, 130);

	link_state.isReplyCorrupt = false;
	theDrive.myReplyUnit = 2;
	start = k_uptime_get();
	zassert_equal(protocol.ClearAlarm(), Reply::Missing);
	zassert_between_inclusive(k_uptime_get() - start, 100, 130);
}

// The whole chain: inputs, state machine, drive, Modbus, simulated drive

namespace
{
	class System
	{
	public:
		System()
		{
			myInputs.myIsEStopPressed = false;
		}

		void RunFor(std::int64_t aTimeMs)
		{
			const std::int64_t end{k_uptime_get() + aTimeMs};
			while (k_uptime_get() < end)
			{
				const std::int64_t now{k_uptime_get()};
				const std::uint32_t elapsedMs{static_cast<std::uint32_t>(now - myLast)};
				myDrive.SetTarget(myMachine.Decide(myInputs, myDrive.GetStatus(), elapsedMs));
				static_cast<void>(myDrive.Step(elapsedMs, false));
				myLast = now;
				myInputs.myEncoderSteps = 0;
				theDrive.Turn(50);
				k_msleep(10);
			}
		}

		State GetState() const { return myMachine.GetState(); }

		std::int64_t myLast{k_uptime_get()};
		Drive myDrive{protocol};
		Machine myMachine{Config{}};
		Inputs myInputs{};
	};
}

ZTEST(system, test_run_stop_and_estop)
{
	theDrive.myParameters[98] = 1; // left enabled by a controller that died
	theDrive.myParameters[137] = 500;
	System system;
	system.RunFor(500);
	zassert_equal(theDrive.myParameters[98], 0);
	zassert_equal(theDrive.myParameters[137], 0);
	zassert_equal(system.GetState(), State::Stopped);

	system.myInputs.myEncoderSteps = 20; // 20% of 5000 r/min
	system.RunFor(20);
	system.myInputs.mySelector = SelectorPosition::Reverse;
	system.RunFor(2000);
	zassert_equal(theDrive.mySpeed, -1000);
	zassert_equal(system.myDrive.GetStatus().mySpeed, -1000);

	system.myInputs.mySelector = SelectorPosition::Off;
	system.RunFor(100);
	zassert_equal(theDrive.myParameters[98], 1, "brakes first");
	system.RunFor(2000);
	zassert_equal(theDrive.mySpeed, 0);
	zassert_equal(theDrive.myParameters[98], 0);

	system.myInputs.mySelector = SelectorPosition::Forward;
	system.RunFor(500);
	zassert_equal(theDrive.myParameters[98], 1);
	system.myInputs.myIsEStopPressed = true;
	system.RunFor(30);
	zassert_equal(theDrive.myParameters[98], 0);
}

ZTEST(system, test_estop_gets_through_a_bad_cable)
{
	System system;
	system.RunFor(500);
	system.myInputs.mySelector = SelectorPosition::Forward;
	system.RunFor(500);
	zassert_equal(theDrive.myParameters[98], 1);

	link_state.isCut = true;
	system.myInputs.myIsEStopPressed = true;
	system.RunFor(1000);
	zassert_equal(theDrive.myParameters[98], 1, "can't be stopped over a cut cable");
	link_state.isCut = false;
	system.RunFor(150);
	zassert_equal(theDrive.myParameters[98], 0);

	system.myInputs.myIsEStopPressed = false;
	system.RunFor(1000);
	zassert_equal(theDrive.myParameters[98], 0, "doesn't restart");
}

ZTEST(system, test_alarm_and_clear)
{
	System system;
	system.RunFor(500);
	theDrive.myAlarmCode = 4;
	system.RunFor(200);
	zassert_equal(system.GetState(), State::Alarm);
	system.myInputs.myIsAlarmClearPressed = true;
	system.RunFor(300);
	zassert_equal(theDrive.myAlarmCode, 0);
	zassert_equal(system.GetState(), State::Stopped);
}

ZTEST(system, test_change_at_the_drive_stops_the_spindle)
{
	System system;
	system.RunFor(500);
	system.myInputs.myEncoderSteps = 20;
	system.myInputs.mySelector = SelectorPosition::Forward;
	system.RunFor(1000);
	zassert_equal(theDrive.mySpeed, 1000);
	theDrive.myParameters[137] = 3000;
	system.RunFor(600);
	zassert_equal(system.GetState(), State::Mismatch);
	zassert_equal(theDrive.myParameters[98], 0);
	zassert_equal(theDrive.myParameters[137], 0);
}
