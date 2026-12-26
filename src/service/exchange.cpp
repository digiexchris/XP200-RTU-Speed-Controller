// SPDX-License-Identifier: MIT

#include "service/exchange.hpp"

#include <iterator>

namespace Spindle
{
	namespace
	{
		constexpr std::uint32_t refusalBit{0x80U};
		constexpr std::uint32_t byteBase{256U};

		std::size_t GetReplyLength(std::size_t aCount) { return (aCount <= maxValueCount) ? ((2U * aCount) + 1U) : 0U; }
	}

	void PutWord(Message &aMessage, std::uint32_t aValue)
	{
		const std::size_t index{static_cast<std::size_t>(aMessage.myLength)};
		aMessage.myData[index] = static_cast<std::uint8_t>((aValue / byteBase) % byteBase);
		aMessage.myData[index + 1U] = static_cast<std::uint8_t>(aValue % byteBase);
		aMessage.myLength = static_cast<std::uint8_t>(index + 2U);
	}

	bool IsRefusal(const Message &aMessage) { return static_cast<std::uint32_t>(aMessage.myCode) >= refusalBit; }

	bool Explain(Answer anAnswer, const Message &aMessage, Sink &aSink)
	{
		bool isDone{false};
		switch (anAnswer)
		{
		case Answer::Reply:
			isDone = !IsRefusal(aMessage);
			if (!isDone)
			{
				aSink.Write("The drive refused: error ");
				WriteNumber(aSink, static_cast<std::int32_t>(aMessage.myData[0]));
				aSink.Write("\n");
			}
			break;
		case Answer::NoReply:
			aSink.Write("The drive doesn't answer\n");
			break;
		case Answer::NeedsRaw:
			aSink.Write("Only in raw mode. Turn it on with: manual raw\n");
			break;
		case Answer::Forbidden:
			aSink.Write("Not allowed: the panel, the e-stop or the link might stop working\n");
			break;
		}
		return isDone;
	}

	Values Read(Backend &aBackend, std::uint8_t aCode, std::uint32_t anAddress, std::size_t aCount)
	{
		Values values;
		values.myReply.myCode = aCode;
		PutWord(values.myReply, anAddress);
		PutWord(values.myReply, static_cast<std::uint32_t>(aCount));
		std::uint32_t timeUs{0U};
		values.myAnswer = aBackend.Ask(values.myReply, timeUs);
		const std::size_t length{static_cast<std::size_t>(values.myReply.myLength)};
		values.myIsValid = (values.myAnswer == Answer::Reply) && !IsRefusal(values.myReply) && (length == GetReplyLength(aCount));
		if (values.myIsValid)
		{
			// The first byte is the length. The array has room for all values.
			auto next{std::next(values.myReply.myData.begin())};
			for (std::int16_t &value : values.myValues)
			{
				const std::uint32_t high{static_cast<std::uint32_t>(*next)};
				next = std::next(next);
				const std::uint32_t low{static_cast<std::uint32_t>(*next)};
				next = std::next(next);
				value = static_cast<std::int16_t>(static_cast<std::uint16_t>((high * byteBase) + low));
			}
		}
		return values;
	}

	bool ExplainValues(const Values &someValues, Sink &aSink)
	{
		const bool isDone{Explain(someValues.myAnswer, someValues.myReply, aSink)};
		if (isDone && !someValues.myIsValid)
		{
			aSink.Write("The reply doesn't have the right length\n");
		}
		return isDone && someValues.myIsValid;
	}
}
