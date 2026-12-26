// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "service/networkplan.hpp"

using Spindle::NetworkAction;
using Spindle::NetworkPlan;

ZTEST_SUITE(network_plan, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(network_plan, test_access_point_without_a_network)
{
	NetworkPlan plan{false};
	zassert_equal(plan.Update(false, 0U), NetworkAction::StartAccessPoint);
	zassert_true(plan.IsAccessPoint());
	zassert_equal(plan.Update(false, 100000U), NetworkAction::None, "only once");
}

ZTEST(network_plan, test_joins_the_network)
{
	NetworkPlan plan{true};
	zassert_equal(plan.Update(false, 0U), NetworkAction::Join);
	zassert_equal(plan.Update(false, NetworkPlan::joinTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(true, 1U), NetworkAction::None);
	zassert_false(plan.IsAccessPoint());
	zassert_equal(plan.Update(true, 100000U), NetworkAction::None);
}

ZTEST(network_plan, test_access_point_if_joining_fails)
{
	NetworkPlan plan{true};
	static_cast<void>(plan.Update(false, 0U));
	zassert_equal(plan.Update(false, NetworkPlan::joinTimeMs), NetworkAction::StartAccessPoint);
	zassert_true(plan.IsAccessPoint());
	zassert_equal(plan.Update(false, 100000U), NetworkAction::None);
}

ZTEST(network_plan, test_keeps_trying_after_it_has_worked)
{
	NetworkPlan plan{true};
	static_cast<void>(plan.Update(false, 0U));
	static_cast<void>(plan.Update(true, 1000U));
	zassert_equal(plan.Update(false, 1000U), NetworkAction::Join);
	zassert_equal(plan.Update(false, NetworkPlan::retryTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(false, 1U), NetworkAction::Join);
	zassert_equal(plan.Update(false, NetworkPlan::retryTimeMs), NetworkAction::Join);
	zassert_false(plan.IsAccessPoint());
	zassert_equal(plan.Update(true, 1000U), NetworkAction::None);
}
