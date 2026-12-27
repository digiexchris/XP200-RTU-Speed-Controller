// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "fakebackend.hpp"
#include "service/networklist.hpp"
#include "service/networkstatus.hpp"

#include <string>

using Spindle::NetworkList;
using Spindle::NetworkMode;
using Spindle::NetworkStatus;

namespace
{
	std::string Show(const NetworkList &aList)
	{
		Text text{};
		aList.Write(text);
		return text.myText;
	}
}

ZTEST_SUITE(network_list, nullptr, nullptr, nullptr, nullptr, nullptr);
ZTEST_SUITE(network_status, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(network_list, test_strongest_first)
{
	NetworkList list{};
	zassert_str_equal(Show(list).c_str(), "");
	list.Add("Shop", -60, false);
	list.Add("Cafe, next door", -80, true);
	list.Add("Office", -45, false);
	zassert_str_equal(Show(list).c_str(), "-45,secured,Office\n-60,secured,Shop\n-80,open,Cafe, next door\n");
}

ZTEST(network_list, test_one_line_for_each_name)
{
	NetworkList list{};
	list.Add("Shop", -60, false);
	list.Add("Office", -50, false);
	list.Add("Shop", -40, false);
	list.Add("Shop", -70, false);
	zassert_str_equal(Show(list).c_str(), "-40,secured,Shop\n-50,secured,Office\n");
}

ZTEST(network_list, test_names_that_cannot_be_shown_are_left_out)
{
	NetworkList list{};
	list.Add("", -40, false);
	list.Add("two\nlines", -40, false);
	list.Add("\x7F", -40, false);
	list.Add(std::string(33U, 'x'), -40, false);
	zassert_str_equal(Show(list).c_str(), "");
	list.Add(std::string(32U, 'x'), -40, false);
	list.Add("Caf\xC3\xA9", -50, true);
	zassert_str_equal(Show(list).c_str(), ("-40,secured," + std::string(32U, 'x') + "\n-50,open,Caf\xC3\xA9\n").c_str());
}

ZTEST(network_list, test_keeps_the_strongest_if_there_are_too_many)
{
	NetworkList list{};
	for (int i{0}; i < 20; ++i)
	{
		list.Add("Net" + std::to_string(i), static_cast<std::int8_t>(-90 + i), false);
	}
	list.Add("Weak", -95, false);
	const std::string text{Show(list)};
	zassert_equal(text.find("-71,secured,Net19\n"), 0U, "%s", text.c_str());
	zassert_not_equal(text.find("-86,secured,Net4\n"), std::string::npos);
	zassert_equal(text.find("Net3\n"), std::string::npos);
	zassert_equal(text.find("Weak"), std::string::npos);
}

ZTEST(network_status, test_address)
{
	NetworkStatus status{};
	Text text{};
	Spindle::WriteAddress(text, status);
	zassert_true(text.myText.empty());
	zassert_false(Spindle::HasAddress(status));
	status.myAddress = {192U, 168U, 4U, 1U};
	zassert_true(Spindle::HasAddress(status));
	Spindle::WriteAddress(text, status);
	zassert_str_equal(text.myText.c_str(), "192.168.4.1");
}

ZTEST(network_status, test_equal_only_if_everything_is)
{
	const NetworkStatus status{};
	zassert_true(status == NetworkStatus{});
	NetworkStatus other{status};
	other.myName[0] = 'x';
	zassert_false(status == other);
	other = status;
	other.myAddress[3] = 1U;
	zassert_false(status == other);
	other = status;
	other.myMode = NetworkMode::Joined;
	zassert_false(status == other);
}
