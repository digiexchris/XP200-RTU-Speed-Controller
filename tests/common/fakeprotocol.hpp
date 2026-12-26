// SPDX-License-Identifier: MIT

#ifndef FAKEPROTOCOL_HPP
#define FAKEPROTOCOL_HPP

// A drive that does at once what it is told, and remembers what that was.

#include "control/driveprotocol.hpp"

#include <array>
#include <cstdint>
#include <optional>

enum class Sent : std::uint8_t
{
	None,
	Enable,
	Disable,
	Speed,
	Hold,
	Release,
	ClearAlarm,
	Write,
	Store,
	Raw,
	// From here on, nothing changes.
	ReadSpeed,
	ReadAlarm,
	Read
};

class FakeProtocol final : public Spindle::DriveProtocol
{
public:
	using Reply = Spindle::Reply;
	static constexpr std::uint16_t enabled{98U};
	static constexpr std::uint16_t speed{137U};
	static constexpr std::uint16_t held{121U};
	static constexpr std::uint16_t maxSpeed{75U};

	FakeProtocol()
	{
		myParameters[maxSpeed] = 5000;
		myStored = myParameters;
	}

	bool Open() override { return myIsOpen; }
	Reply SetEnabled(bool anIsEnabled) override { return Set(anIsEnabled ? Sent::Enable : Sent::Disable, enabled, anIsEnabled ? 1 : 0); }
	Reply SetSpeed(std::int16_t aSpeed) override { return Set(Sent::Speed, speed, aSpeed); }
	Reply SetPositionHeld(bool anIsHeld) override { return Set(anIsHeld ? Sent::Hold : Sent::Release, held, anIsHeld ? 100 : 0); }
	Reply WriteParameter(std::uint16_t aParameter, std::int16_t aValue) override { return Set(Sent::Write, aParameter, aValue); }

	Reply ClearAlarm() override
	{
		const Reply reply{Receive(Sent::ClearAlarm, 0U)};
		myAlarmCode = (reply == Reply::Done) ? std::uint16_t{0U} : myAlarmCode;
		return Lose(reply);
	}

	Reply StoreParameters() override
	{
		const Reply reply{Receive(Sent::Store, 0U)};
		if (reply == Reply::Done)
		{
			myStored = myParameters;
			++myStoreCount;
		}
		return Lose(reply);
	}

	std::optional<std::int16_t> ReadSpeed() override
	{
		const std::int16_t actual{IsEnabled() ? GetSpeed() : std::int16_t{0}};
		return (Receive(Sent::ReadSpeed, 0U) == Reply::Done) ? std::optional<std::int16_t>{actual} : std::nullopt;
	}

	std::optional<std::uint16_t> ReadAlarmCode() override
	{
		return (Receive(Sent::ReadAlarm, 0U) == Reply::Done) ? std::optional<std::uint16_t>{myAlarmCode} : std::nullopt;
	}

	Reply ReadParameter(std::uint16_t aParameter, std::int16_t &aValue) override
	{
		const Reply reply{Receive(Sent::Read, aParameter)};
		aValue = (reply == Reply::Done) ? myParameters[aParameter] : aValue;
		return reply;
	}

	// Reads and writes of one or more parameters work, the rest is just answered.
	bool Exchange(Spindle::Message &aMessage) override
	{
		const std::uint16_t first{static_cast<std::uint16_t>((aMessage.myData[0] * 256U) + aMessage.myData[1])};
		const std::uint16_t second{static_cast<std::uint16_t>((aMessage.myData[2] * 256U) + aMessage.myData[3])};
		const bool isRead{(aMessage.myCode == 0x03U) || (aMessage.myCode == 0x04U)};
		const bool isHidden{(aMessage.myCode == 0x03U) && (myMissingParameter != 0U) && (first <= myMissingParameter) && (myMissingParameter < (first + second))};
		const Reply received{Receive(Sent::Raw, first)};
		const Reply reply{((received == Reply::Done) && isHidden) ? Reply::Refused : received};
		if (isRead)
		{
			aMessage.myData[0] = static_cast<std::uint8_t>(second * 2U);
			for (std::uint16_t i{0U}; i < second; ++i)
			{
				const std::uint16_t value{static_cast<std::uint16_t>((aMessage.myCode == 0x03U) ? myParameters[first + i] : GetStatusValue(first + i))};
				aMessage.myData[(2U * i) + 1U] = static_cast<std::uint8_t>(value / 256U);
				aMessage.myData[(2U * i) + 2U] = static_cast<std::uint8_t>(value % 256U);
			}
			aMessage.myLength = static_cast<std::uint8_t>((2U * second) + 1U);
		}
		if ((aMessage.myCode == 0x06U) && (reply == Reply::Done))
		{
			myParameters[first] = static_cast<std::int16_t>(second);
		}
		if (reply == Reply::Refused)
		{
			aMessage.myCode = static_cast<std::uint8_t>(aMessage.myCode + 0x80U);
			aMessage.myLength = 1U;
			aMessage.myData[0] = 4U;
		}
		return reply != Reply::Missing;
	}

	[[nodiscard]] bool IsEnabled() const { return myParameters[enabled] != 0; }
	[[nodiscard]] bool IsHeld() const { return myParameters[held] != 0; }
	[[nodiscard]] std::int16_t GetSpeed() const { return myParameters[speed]; }

	// Off and on again.
	void Restart()
	{
		myParameters = myStored;
		myAlarmCode = 0U;
	}

	std::array<std::int16_t, 210> myParameters{};
	std::array<std::int16_t, 210> myStored{};
	std::uint32_t myMessageCount{0U};
	std::uint32_t myStoreCount{0U};
	std::uint16_t myAlarmCode{0U};
	std::uint16_t myLastParameter{0U};
	std::uint16_t myRefusedParameter{0U}; // to write; 0: none
	std::uint16_t myMissingParameter{0U}; // refused to read, too
	Sent myLast{Sent::None};
	void (*myHook)(){nullptr}; // called for each message
	bool myIsOpen{true};
	bool myIsConnected{true};
	bool myIsRefusingWrites{false};
	bool myIsRefusingStore{false};
	bool myIsReplyLost{false}; // writes are carried out, but not confirmed

private:
	std::int16_t GetStatusValue(int anAddress) const
	{
		const std::int16_t actual{IsEnabled() ? GetSpeed() : std::int16_t{0}};
		return (anAddress == 0) ? actual : ((anAddress == 0x1A) ? static_cast<std::int16_t>(myAlarmCode) : std::int16_t{0});
	}

	Reply Receive(Sent aMessage, std::uint16_t aParameter)
	{
		myLast = aMessage;
		myLastParameter = aParameter;
		++myMessageCount;
		if (myHook != nullptr)
		{
			myHook();
		}
		if (!myIsConnected)
		{
			return Reply::Missing;
		}
		const bool isRefused{(aMessage < Sent::ReadSpeed) && (myIsRefusingWrites || ((aMessage == Sent::Write) && (aParameter == myRefusedParameter)))};
		const bool isMissing{(aParameter != 0U) && (aParameter == myMissingParameter) && ((aMessage == Sent::Write) || (aMessage == Sent::Read))};
		const bool isStoreRefused{(aMessage == Sent::Store) && myIsRefusingStore};
		return (isRefused || isMissing || isStoreRefused) ? Reply::Refused : Reply::Done;
	}

	Reply Set(Sent aMessage, std::uint16_t aParameter, std::int16_t aValue)
	{
		const Reply reply{Receive(aMessage, aParameter)};
		myParameters[aParameter] = (reply == Reply::Done) ? aValue : myParameters[aParameter];
		return Lose(reply);
	}

	Reply Lose(Reply aReply) const { return myIsReplyLost ? Reply::Missing : aReply; }
};

#endif
