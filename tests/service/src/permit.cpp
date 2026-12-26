// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "control/permit.hpp"

#include <initializer_list>

using Spindle::Check;
using Spindle::Message;
using Spindle::Verdict;

namespace
{
	Message MakeMessage(std::uint8_t aCode, std::initializer_list<std::uint8_t> someData)
	{
		Message message{};
		message.myCode = aCode;
		for (const std::uint8_t byte : someData)
		{
			message.myData[message.myLength] = byte;
			++message.myLength;
		}
		return message;
	}

	Message MakeWrite(std::uint8_t aParameter, std::uint8_t aValue) { return MakeMessage(0x06, {0x00, aParameter, 0x00, aValue}); }
}

ZTEST_SUITE(permit, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(permit, test_reads_are_always_allowed)
{
	for (const bool isRaw : {false, true})
	{
		zassert_equal(Check(MakeMessage(0x03, {0, 4, 0, 1}), isRaw), Verdict::Allowed);
		zassert_equal(Check(MakeMessage(0x04, {0, 0, 0, 1}), isRaw), Verdict::Allowed);
	}
}

ZTEST(permit, test_what_changes_something_needs_raw_mode)
{
	for (const Message &message : {MakeWrite(98, 1), MakeWrite(137, 1), MakeWrite(121, 1), MakeWrite(75, 100), MakeMessage(0x43, {}), MakeMessage(0x08, {0, 0, 0, 1})})
	{
		zassert_equal(Check(message, false), Verdict::NeedsRaw, "%u", message.myCode);
		zassert_equal(Check(message, true), Verdict::Allowed, "%u", message.myCode);
	}
}

ZTEST(permit, test_dangerous_messages_are_always_forbidden)
{
	for (const bool isRaw : {false, true})
	{
		// A forced input, the way the motor stops, and a parameter that isn't described.
		for (const std::uint8_t parameter : {120, 122, 123, 124, 136, 164, 8})
		{
			zassert_equal(Check(MakeWrite(parameter, 1), isRaw), Verdict::Forbidden, "Pr%u", parameter);
		}
		zassert_equal(Check(MakeWrite(100, 15), isRaw), Verdict::Forbidden);
		// Too short to tell what it writes to.
		zassert_equal(Check(MakeMessage(0x06, {0x00}), isRaw), Verdict::Forbidden);
		// Several parameters at once, and enabling in a way that Pr098=0 may not undo.
		zassert_equal(Check(MakeMessage(0x10, {0, 137, 0, 1, 2, 0, 0}), isRaw), Verdict::Forbidden);
		zassert_equal(Check(MakeMessage(0x42, {0x55}), isRaw), Verdict::Forbidden);
		// Storing: the drive might keep that it is enabled.
		zassert_equal(Check(MakeMessage(0x41, {}), isRaw), Verdict::Forbidden);
	}
	zassert_equal(Check(MakeMessage(0x06, {0, 100, 0xFF, 0xF1}), true), Verdict::Allowed);
}
