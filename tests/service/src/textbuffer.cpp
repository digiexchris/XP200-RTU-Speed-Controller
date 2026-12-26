// SPDX-License-Identifier: MIT

#include "service/textbuffer.hpp"

#include <zephyr/ztest.h>

#include <string_view>

using Spindle::TextBuffer;

ZTEST_SUITE(textbuffer, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(textbuffer, test_collects_the_texts)
{
	TextBuffer<8U> buffer;
	zassert_true(buffer.GetText().empty());
	buffer.Write("abc");
	buffer.Write("");
	buffer.Write("defgh");
	zassert_true(buffer.GetText() == "abcdefgh");
	zassert_false(buffer.IsFull(), "it all fitted");
}

ZTEST(textbuffer, test_what_does_not_fit_is_lost)
{
	TextBuffer<4U> buffer;
	buffer.Write("abc");
	buffer.Write("def");
	zassert_true(buffer.GetText() == "abcd");
	zassert_true(buffer.IsFull());
	buffer.Write("g");
	zassert_true(buffer.GetText() == "abcd");
	zassert_true(buffer.IsFull());
}

ZTEST(textbuffer, test_can_be_used_again)
{
	TextBuffer<4U> buffer;
	buffer.Write("abcdef");
	buffer.Clear();
	zassert_true(buffer.GetText().empty());
	zassert_false(buffer.IsFull());
	buffer.Write("xyz");
	zassert_true(buffer.GetText() == "xyz");
}
