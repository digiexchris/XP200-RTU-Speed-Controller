// SPDX-License-Identifier: MIT

// Runs on the emulated ESP32-S3, against scripts/drivesimulator.py on the other end of
// its serial port. Start both with scripts/qemutest.py.

#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/modbus/modbus.h>
#include <zephyr/ztest.h>

#include "control/drive.hpp"
#include "machine/machine.hpp"
#include "modbus/modbusprotocol.hpp"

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
	const char *const interfaceName{DEVICE_DT_NAME(DT_CHOSEN(zephyr_modbus_serial))};
	constexpr std::uint8_t unitId{1};
	constexpr std::uint16_t pr098{98};
	constexpr std::uint16_t pr075{75};
	constexpr std::uint16_t pr121{121};
	constexpr std::int16_t maxSpeed{5000};
	constexpr std::uint16_t pr137{137};

	// The simulator's test commands.
	enum class Test : std::uint16_t
	{
		SetAlarm = 0xF000,
		IgnoreNext,
		RefuseNext,
		CorruptNext,
		DelayNextMs,
		ResponseMs,
		Restart
	};

	ModbusProtocol protocol{interfaceName};
	int interface{-1};

	// The tests' own messages may take a few tries, if the computer is busy.
	template <typename Send>
	void Retry(Send aSend)
	{
		std::int32_t tries{0};
		while ((aSend() != 0) && (tries < 5))
		{
			k_msleep(200); // let late replies go by
			++tries;
		}
		zassert_true(tries < 5, "the simulated drive doesn't answer");
	}

	void Write(std::uint16_t anAddress, std::uint16_t aValue)
	{
		Retry([&]() { return modbus_write_holding_reg(interface, unitId, anAddress, aValue); });
	}

	void Command(Test aCommand, std::uint16_t aValue)
	{
		Write(static_cast<std::uint16_t>(aCommand), aValue);
	}

	// What the drive really has, whatever our own code thinks.
	std::int16_t ReadParameter(std::uint16_t anAddress)
	{
		std::uint16_t value{0};
		Retry([&]() { return modbus_read_holding_regs(interface, unitId, anAddress, &value, 1); });
		return static_cast<std::int16_t>(value);
	}

	void *Setup()
	{
		interface = modbus_iface_get_by_name(interfaceName);
		zassert_true(protocol.Open());
		return nullptr;
	}

	void Before(void *)
	{
		for (const Test command : {Test::ResponseMs, Test::IgnoreNext, Test::RefuseNext, Test::CorruptNext, Test::SetAlarm})
		{
			Command(command, 0);
		}
		Write(pr075, maxSpeed);
		Write(pr121, 0);
		Write(pr137, 0);
		Write(pr098, 1); // brake
		k_msleep(200);
		Write(pr098, 0);
	}

	class Bench
	{
	public:
		explicit Bench(std::int16_t aSpeed = 1000)
		{
			myInputs.myIsEStopPressed = false;
			myInputs.myEncoderSteps = (aSpeed * 100) / maxSpeed;
		}

		// The control loop, as in the firmware's main.
		void RunFor(std::int32_t aTimeMs)
		{
			const std::int64_t end{k_uptime_get() + aTimeMs};
			while (k_uptime_get() < end)
			{
				const std::uint32_t elapsedMs{static_cast<std::uint32_t>(k_uptime_delta(&myLast))};
				myDrive.SetTarget(myMachine.Decide(myInputs, myDrive.GetStatus(), elapsedMs));
				static_cast<void>(myDrive.Step(elapsedMs, false));
				myInputs.myEncoderSteps = 0;
				k_msleep(10);
			}
		}

		void MakeRunning()
		{
			RunFor(500);
			zassert_equal(GetState(), State::Stopped);
			myInputs.mySelector = SelectorPosition::Forward;
			RunFor(1000);
			zassert_equal(GetState(), State::Running);
			zassert_equal(GetSpeed(), 1000);
		}

		State GetState() const { return myMachine.GetState(); }
		std::int16_t GetSpeed() const { return myDrive.GetStatus().mySpeed; }

		Drive myDrive{protocol};
		Machine myMachine{Config{}};
		std::int64_t myLast{k_uptime_get()};
		Inputs myInputs{};
	};
}

ZTEST(messages, test_enable_and_disable)
{
	zassert_equal(protocol.SetEnabled(true), Reply::Done);
	zassert_equal(ReadParameter(pr098), 1);
	zassert_equal(protocol.SetEnabled(false), Reply::Done);
	zassert_equal(ReadParameter(pr098), 0);
}

ZTEST(messages, test_speed_both_ways)
{
	zassert_equal(protocol.SetSpeed(-1500), Reply::Done);
	zassert_equal(ReadParameter(pr137), -1500);
	zassert_equal(protocol.SetEnabled(true), Reply::Done);
	k_msleep(500);
	zassert_equal(protocol.ReadSpeed().value_or(0), -1500);
	zassert_equal(protocol.SetSpeed(800), Reply::Done);
	k_msleep(500);
	zassert_equal(protocol.ReadSpeed().value_or(0), 800);
}

ZTEST(messages, test_position_hold)
{
	zassert_equal(protocol.SetPositionHeld(true), Reply::Done);
	zassert_equal(ReadParameter(pr121), 100);
	zassert_equal(protocol.SetPositionHeld(false), Reply::Done);
	zassert_equal(ReadParameter(pr121), 0);
}

ZTEST(messages, test_alarm)
{
	zassert_equal(protocol.ReadAlarmCode().value_or(99), 0);
	Command(Test::SetAlarm, 12);
	zassert_equal(protocol.ReadAlarmCode().value_or(99), 12);
	zassert_equal(protocol.ClearAlarm(), Reply::Done);
	zassert_equal(protocol.ReadAlarmCode().value_or(99), 0);
}

ZTEST(messages, test_refusals)
{
	Command(Test::RefuseNext, 4);
	zassert_equal(protocol.SetEnabled(true), Reply::Refused);
	zassert_equal(protocol.ClearAlarm(), Reply::Refused);
	zassert_false(protocol.ReadSpeed().has_value());
	zassert_false(protocol.ReadAlarmCode().has_value());
	zassert_equal(ReadParameter(pr098), 0);
}

ZTEST(messages, test_no_reply)
{
	Command(Test::IgnoreNext, 1);
	const std::int64_t start{k_uptime_get()};
	zassert_equal(protocol.SetEnabled(false), Reply::Missing);
	zassert_between_inclusive(k_uptime_get() - start, 95, 150);
	zassert_equal(protocol.SetEnabled(false), Reply::Done, "the next message works");
}

ZTEST(messages, test_corrupt_replies)
{
	Command(Test::CorruptNext, 3);
	zassert_equal(protocol.SetSpeed(100), Reply::Missing);
	zassert_false(protocol.ReadSpeed().has_value());
	zassert_equal(protocol.ClearAlarm(), Reply::Missing);
	zassert_equal(protocol.SetSpeed(100), Reply::Done, "the next message works");
}

// A stop may only count as confirmed once the drive really has it.
ZTEST(messages, test_late_reply_does_not_confirm_a_stop)
{
	for (std::uint16_t delayMs{90}; delayMs <= 210; delayMs += 20)
	{
		zassert_equal(protocol.SetEnabled(true), Reply::Done);
		Command(Test::DelayNextMs, delayMs);
		static_cast<void>(protocol.ReadSpeed());

		std::int32_t tries{0};
		bool isConfirmed{false};
		while (!isConfirmed && (tries < 5))
		{
			isConfirmed = (protocol.SetEnabled(false) == Reply::Done);
			++tries;
		}
		zassert_true(isConfirmed, "with a reply %u ms late", delayMs);
		k_msleep(300); // let any other late replies go by
		zassert_equal(ReadParameter(pr098), 0);
	}
}

// Each reply could be taken for the answer to the next message, without end.
ZTEST(messages, test_recovers_from_a_late_reply)
{
	for (const std::uint16_t responseMs : {0, 10, 20, 40, 60})
	{
		Command(Test::ResponseMs, responseMs);
		Command(Test::DelayNextMs, 110);
		static_cast<void>(protocol.ReadSpeed());

		// The drive has to catch up first. The slower it is, the longer that takes.
		for (std::int16_t i{0}; i < 2; ++i)
		{
			static_cast<void>(protocol.SetSpeed(i));
			static_cast<void>(protocol.ReadAlarmCode());
		}
		for (std::int16_t i{0}; i < 4; ++i)
		{
			zassert_equal(protocol.SetSpeed(i), Reply::Done, "response time %u ms", responseMs);
			zassert_true(protocol.ReadAlarmCode().has_value(), "response time %u ms", responseMs);
		}
	}
}

ZTEST(messages, test_many_messages)
{
	std::int32_t failures{0};
	for (std::int16_t i{0}; i < 40; ++i)
	{
		const bool isDone{(protocol.SetSpeed(i) == Reply::Done) && protocol.ReadSpeed().has_value() && protocol.ReadAlarmCode().has_value()};
		failures += isDone ? 0 : 1;
	}
	zassert_equal(failures, 0, "%d of 40 failed", failures);
	zassert_equal(ReadParameter(pr137), 39);
}

// The whole system: the state machine and the drive's side too.

ZTEST(system, test_motor_left_running_is_stopped_at_power_up)
{
	Write(pr137, 500);
	Write(pr098, 1);
	k_msleep(300);
	Bench bench{};
	bench.RunFor(1); // one pass
	zassert_equal(ReadParameter(pr098), 0);
	bench.RunFor(500);
	zassert_equal(ReadParameter(pr137), 0);
}

ZTEST(system, test_run_and_stop)
{
	Bench bench{};
	bench.MakeRunning();
	bench.myInputs.mySelector = SelectorPosition::Off;
	bench.RunFor(1000);
	zassert_equal(bench.GetState(), State::Stopped);
	zassert_equal(bench.GetSpeed(), 0);
	zassert_equal(ReadParameter(pr098), 0);
}

ZTEST(system, test_hold)
{
	Bench bench{};
	bench.MakeRunning();
	bench.myInputs.mySelector = SelectorPosition::Off;
	bench.myInputs.myIsHoldPressed = true;
	bench.RunFor(1000);
	zassert_equal(bench.GetState(), State::Holding);
	zassert_equal(ReadParameter(pr121), 100);
	zassert_equal(ReadParameter(pr098), 1);
}

ZTEST(system, test_estop_disables_the_drive_at_once)
{
	Bench bench{};
	bench.MakeRunning();
	bench.myInputs.myIsEStopPressed = true;
	bench.RunFor(1); // one pass
	zassert_equal(ReadParameter(pr098), 0);
}

ZTEST(system, test_estop_gets_through_missing_and_corrupt_replies)
{
	Bench bench{};
	bench.MakeRunning();
	Command(Test::IgnoreNext, 2);
	Command(Test::CorruptNext, 1);
	bench.myInputs.myIsEStopPressed = true;
	bench.RunFor(600);
	zassert_equal(ReadParameter(pr098), 0);
	zassert_equal(ReadParameter(pr137), 0);
}

ZTEST(system, test_alarm_and_clear)
{
	Bench bench{};
	bench.MakeRunning();
	Command(Test::SetAlarm, 9);
	bench.RunFor(300);
	zassert_equal(bench.GetState(), State::Alarm);
	zassert_equal(ReadParameter(pr098), 0);

	bench.myInputs.myIsAlarmClearPressed = true;
	bench.RunFor(300);
	zassert_equal(bench.GetState(), State::Alarm, "the switch is still at Fwd");
	bench.myInputs.myIsAlarmClearPressed = false;
	bench.myInputs.mySelector = SelectorPosition::Off;
	bench.RunFor(100);
	bench.myInputs.myIsAlarmClearPressed = true;
	bench.RunFor(400);
	zassert_equal(bench.GetState(), State::Stopped);
	zassert_equal(ReadParameter(pr098), 0);
}

ZTEST(system, test_lost_connection_needs_the_switch_at_off)
{
	Bench bench{};
	bench.MakeRunning();
	Command(Test::IgnoreNext, 6);
	bench.RunFor(500);
	zassert_equal(bench.GetState(), State::Disconnected);
	bench.RunFor(1000);
	zassert_equal(bench.GetState(), State::Interlocked);
	zassert_equal(ReadParameter(pr098), 0);

	bench.myInputs.mySelector = SelectorPosition::Off;
	bench.RunFor(200);
	zassert_equal(bench.GetState(), State::Stopped);
}

ZTEST(system, test_new_parameters_and_the_restart_that_they_need)
{
	constexpr std::uint16_t pr038{38};
	Write(pr038, 6);
	Bench bench{};
	bench.RunFor(500);
	Spindle::Changes changes{};
	changes.myChanges[0] = {pr038, 7, 6};
	changes.myCount = 1;
	changes.myIsPending = true;
	zassert_true(bench.myMachine.StartSetup());
	bench.RunFor(100);
	zassert_true(bench.myMachine.StartSynchronizing());
	bench.myDrive.Synchronize(changes);
	bench.RunFor(7000); // the drive needs 5 s to store them
	zassert_equal(ReadParameter(pr038), 7);
	zassert_equal(bench.GetState(), State::RestartNeeded);

	Command(Test::Restart, 1);
	bench.RunFor(1000);
	zassert_equal(bench.GetState(), State::Stopped);
	zassert_equal(ReadParameter(pr038), 7, "stored");
}

ZTEST_SUITE(messages, nullptr, Setup, Before, nullptr, nullptr);
ZTEST_SUITE(system, nullptr, nullptr, Before, nullptr, nullptr);
