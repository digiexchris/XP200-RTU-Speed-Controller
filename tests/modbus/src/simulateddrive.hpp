// SPDX-License-Identifier: MIT

#ifndef SIMULATEDDRIVE_HPP
#define SIMULATEDDRIVE_HPP

#include <array>
#include <cstdint>

// An XP200 as its manual describes it, on Zephyr's Modbus server.
struct SimulatedDrive
{
	void Start();
	void Reset();

	// One step of the motor: towards the set speed when enabled, else coasting.
	void Turn(std::int16_t aSpeedChange);

	std::array<std::uint16_t, 200> myParameters{};
	std::uint32_t myStoreCount{0};
	std::int16_t mySpeed{0};
	std::uint16_t myAlarmCode{0};
	std::uint8_t myReplyUnit{1};
	bool myIsRefusing{false};
};

extern SimulatedDrive theDrive;

#endif
