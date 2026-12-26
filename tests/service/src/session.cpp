// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "service/session.hpp"

using Spindle::Sessions;

ZTEST_SUITE(session, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(session, test_login_and_logout)
{
	Sessions sessions{};
	zassert_false(sessions.IsKey(0U));
	zassert_false(sessions.IsKey(7U));
	sessions.Start(7U);
	sessions.Start(8U);
	zassert_true(sessions.IsKey(7U));
	zassert_true(sessions.IsKey(8U));
	zassert_false(sessions.IsKey(0U));
	sessions.End(7U);
	zassert_false(sessions.IsKey(7U));
	zassert_true(sessions.IsKey(8U));
	sessions.EndAll();
	zassert_false(sessions.IsKey(8U));
}

ZTEST(session, test_the_oldest_makes_room)
{
	Sessions sessions{};
	for (std::uint64_t key{1U}; key <= (Sessions::maxCount + 1U); ++key)
	{
		sessions.Start(key);
	}
	zassert_false(sessions.IsKey(1U));
	zassert_true(sessions.IsKey(2U));
	zassert_true(sessions.IsKey(Sessions::maxCount + 1U));
}

ZTEST(session, test_guessing_is_slow)
{
	constexpr std::uint32_t start{0xFFFFFF00U}; // the clock wraps around
	Sessions sessions{};
	for (std::uint32_t i{0U}; i < Sessions::maxTryCount; ++i)
	{
		zassert_true(sessions.MayTry(start));
		sessions.NoteWrongPassword(start);
	}
	zassert_false(sessions.MayTry(start + Sessions::lockTimeMs - 1U));
	zassert_true(sessions.MayTry(start + Sessions::lockTimeMs));

	// One more wrong password locks it again at once.
	sessions.NoteWrongPassword(start + Sessions::lockTimeMs);
	zassert_false(sessions.MayTry(start + Sessions::lockTimeMs));
}

ZTEST(session, test_the_right_password_clears_the_count)
{
	Sessions sessions{};
	for (std::uint32_t i{1U}; i < Sessions::maxTryCount; ++i)
	{
		sessions.NoteWrongPassword(0U);
	}
	sessions.Start(7U);
	sessions.NoteWrongPassword(0U);
	zassert_true(sessions.MayTry(0U));
}
