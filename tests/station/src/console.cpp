// SPDX-License-Identifier: MIT

#include <zephyr/shell/shell_dummy.h>
#include <zephyr/ztest.h>

#include "../../service/src/fakebackend.hpp"
#include "service/console.hpp"

#include <string_view>

namespace
{
	FakeBackend backend{};

	std::string_view Execute(const char *aLine, int aResult)
	{
		const struct shell *const shell{shell_backend_dummy_get_ptr()};
		shell_backend_dummy_clear_output(shell);
		zassert_equal(shell_execute_cmd(shell, aLine), aResult, "%s", aLine);
		std::size_t size{0U};
		const char *const text{shell_backend_dummy_get_output(shell, &size)};
		return std::string_view{text, size};
	}

	void *Setup()
	{
		zassert_true(WAIT_FOR(shell_ready(shell_backend_dummy_get_ptr()), 2000000, k_msleep(10)));
		zassert_true(Execute("drive help", -ENODEV).empty() == false, "before the start");
		Spindle::StartConsole(backend);
		return nullptr;
	}
}

ZTEST_SUITE(console, nullptr, Setup, nullptr, nullptr, nullptr);

ZTEST(console, test_help)
{
	const std::string_view text{Execute("drive help", 0)};
	zassert_not_equal(text.find("status"), std::string_view::npos);
	zassert_not_equal(text.find("raw"), std::string_view::npos, "all commands, as this is the console");
	zassert_not_equal(Execute("drive", 0).find("status"), std::string_view::npos, "help if there is no command");
}

ZTEST(console, test_all_words_arrive)
{
	static_cast<void>(Execute("drive raw 06 00 4b 00 01", 0));
	zassert_equal(backend.myLast.myCode, 0x06);
	zassert_equal(backend.myLast.myLength, 4);
	zassert_equal(backend.myLast.myData[1], 0x4B);
	static_cast<void>(Execute("drive manual on", 0));
	zassert_equal(backend.myOrders.back().first, Spindle::Order::StartManual);
}

ZTEST(console, test_status_has_a_command_of_its_own)
{
	backend.mySnapshot.myNetwork.myMode = Spindle::NetworkMode::Joined;
	backend.mySnapshot.myNetwork.myAddress = {10U, 0U, 0U, 12U};
	zassert_not_equal(Execute("status", 0).find("http://10.0.0.12"), std::string_view::npos);
	zassert_not_equal(Execute("drive status", 0).find("http://10.0.0.12"), std::string_view::npos);
}

ZTEST(console, test_unknown_command)
{
	zassert_not_equal(Execute("drive nonsense", -EINVAL).find("Unknown command"), std::string_view::npos);
}

// The motor stops if nobody is at the console any more.
ZTEST(console, test_activity)
{
	const struct shell *const shell{shell_backend_dummy_get_ptr()};
	static_cast<void>(Execute("drive help", 0));
	zassert_true(Spindle::IsConsoleActive());
	zassert_false(Spindle::IsConsoleActive(), "only once");

	// Someone types, but hasn't pressed Enter yet.
	shell->ctx->cmd_buff_len = 1U;
	zassert_true(Spindle::IsConsoleActive());
	zassert_false(Spindle::IsConsoleActive());
	shell->ctx->cmd_buff_len = 0U;
	zassert_true(Spindle::IsConsoleActive());
	zassert_false(Spindle::IsConsoleActive());
}
