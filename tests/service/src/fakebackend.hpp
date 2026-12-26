// SPDX-License-Identifier: MIT

#ifndef FAKEBACKEND_HPP
#define FAKEBACKEND_HPP

#include "service/commands.hpp"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

class Text final : public Spindle::Sink
{
public:
	void Write(std::string_view aText) override { myText += aText; }
	bool Has(const char *aText) const { return myText.find(aText) != std::string::npos; }
	std::string myText{};
};

// Answers reads, writes and alarm clear like the drive.
class FakeBackend final : public Spindle::Backend
{
public:
	using Answer = Spindle::Answer;
	using Message = Spindle::Message;
	using Order = Spindle::Order;

	FakeBackend() { mySnapshot.myView.myState = Spindle::State::Stopped; }

	Answer Ask(Message &aMessage, std::uint32_t &aTimeUs) override
	{
		++myAskCount;
		myLast = aMessage;
		aTimeUs = 12300U;
		if (myAnswer != Answer::Reply)
		{
			return myAnswer;
		}
		const int address{(aMessage.myData[0] * 256) + aMessage.myData[1]};
		const int count{aMessage.myData[3]};
		if ((aMessage.myCode == 0x03) || (aMessage.myCode == 0x04))
		{
			auto &values{(aMessage.myCode == 0x03) ? myParameters : myStatus};
			for (int i = 0; i < count; ++i)
			{
				if ((aMessage.myCode == 0x03) && (myHidden.count(address + i) != 0U))
				{
					return Refuse(aMessage, 2U);
				}
			}
			aMessage.myData[0] = static_cast<std::uint8_t>(count * 2);
			aMessage.myLength = static_cast<std::uint8_t>((count * 2) + 1);
			for (int i = 0; i < count; ++i)
			{
				const auto value{static_cast<std::uint16_t>(values[address + i])};
				aMessage.myData[(i * 2) + 1] = static_cast<std::uint8_t>(value >> 8);
				aMessage.myData[(i * 2) + 2] = static_cast<std::uint8_t>(value & 0xFF);
			}
		}
		return Answer::Reply;
	}

	bool Give(Order anOrder, std::int16_t aValue) override
	{
		myOrders.emplace_back(anOrder, aValue);
		if (myIsPossible && (anOrder == Order::StartSetup))
		{
			mySnapshot.myView.myState = Spindle::State::Setup;
		}
		return myIsPossible && (myImpossible.count(anOrder) == 0U);
	}

	bool Save(const Spindle::Changes &someChanges) override
	{
		++mySaveCount;
		myChanges = myIsSaved ? someChanges : myChanges;
		return myIsSaved;
	}

	Spindle::Changes GetChanges() override { return myChanges; }
	Spindle::Snapshot GetSnapshot() override { return mySnapshot; }

	static Answer Refuse(Message &aMessage, std::uint8_t aReason)
	{
		aMessage.myCode |= 0x80U;
		aMessage.myData[0] = aReason;
		aMessage.myLength = 1U;
		return Answer::Reply;
	}

	std::map<int, int> myParameters{{4, 1}, {25, 1}, {100, -15}, {181, 1}, {160, 10}, {182, 2}, {183, 1}, {61, 100}, {75, 5000}, {153, 50}};
	std::map<int, int> myStatus{};
	std::set<int> myHidden{};
	std::set<Order> myImpossible{};
	std::vector<std::pair<Order, int>> myOrders{};
	Spindle::Changes myChanges{};
	Spindle::Snapshot mySnapshot{};
	Message myLast{};
	int myAskCount{0};
	int mySaveCount{0};
	Answer myAnswer{Answer::Reply};
	bool myIsPossible{true};
	bool myIsSaved{true};
};

#endif
