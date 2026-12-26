// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "control/settings.hpp"

#include <initializer_list>

using Spindle::IsControlled;
using Spindle::IsSafe;
using Spindle::IsWritable;

ZTEST_SUITE(settings, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(settings, test_only_documented_parameters_are_writable)
{
	for (const std::uint16_t parameter : {0, 2, 4, 5, 60, 75, 100, 137, 169, 183, 207})
	{
		zassert_true(IsWritable(parameter), "Pr%u", parameter);
	}
	// Fixed by the maker, not described, or not a parameter.
	for (const std::uint16_t parameter : {1, 3, 8, 24, 106, 119, 184, 200, 208, 260, 65535})
	{
		zassert_false(IsWritable(parameter), "Pr%u", parameter);
	}
}

ZTEST(settings, test_controlled_parameters)
{
	zassert_true(IsControlled(98));
	zassert_true(IsControlled(121));
	zassert_true(IsControlled(137));
	zassert_false(IsControlled(138));
}

ZTEST(settings, test_values_that_the_readme_asks_for_are_the_only_safe_ones)
{
	struct Case
	{
		std::uint16_t myParameter;
		std::int16_t mySafe;
		std::int16_t myUnsafe;
	};
	for (const Case &item : {Case{4, 1, 0}, Case{25, 1, 0}, Case{100, -15, 15}, Case{120, 0, 10}, Case{122, 0, 1}, Case{123, 0, 1}, Case{124, 0, 1},
							 Case{136, 0, 1}, Case{164, 0, 1}, Case{181, 1, 2}, Case{182, 2, 3}, Case{183, 1, 0}})
	{
		zassert_true(IsSafe(item.myParameter, item.mySafe), "Pr%u", item.myParameter);
		zassert_false(IsSafe(item.myParameter, item.myUnsafe), "Pr%u", item.myParameter);
	}
	zassert_true(IsSafe(75, 6000));
}

// With an inverted SON on an input that isn't connected, the drive would always be enabled.
ZTEST(settings, test_no_other_input_may_enable_the_drive)
{
	for (std::uint16_t parameter{101}; parameter <= 105; ++parameter)
	{
		zassert_false(IsSafe(parameter, 1), "Pr%u", parameter);
		zassert_false(IsSafe(parameter, -1), "Pr%u", parameter);
		zassert_true(IsSafe(parameter, 2), "Pr%u", parameter);
	}
}

ZTEST(settings, test_what_only_works_after_a_restart)
{
	for (const std::uint16_t parameter : {4, 38, 39, 181, 182, 183})
	{
		zassert_true(Spindle::NeedsRestart(parameter), "Pr%u", parameter);
	}
	zassert_false(Spindle::NeedsRestart(75));
}
