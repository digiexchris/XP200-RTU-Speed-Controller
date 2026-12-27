// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "service/networkplan.hpp"

using Spindle::NetworkAction;
using Spindle::NetworkEvents;
using Spindle::NetworkMode;
using Spindle::NetworkPlan;

namespace
{
	constexpr NetworkEvents nothing{};
	constexpr NetworkEvents connected{true, false, false};
	constexpr NetworkEvents searched{false, true, false};
	constexpr NetworkEvents inUse{false, false, true};

	// Until it has its own network, because it couldn't join the user's.
	void FailToJoin(NetworkPlan &aPlan)
	{
		zassert_equal(aPlan.Update(nothing, 0U), NetworkAction::Search);
		zassert_equal(aPlan.Update(searched, 1000U), NetworkAction::Join);
		zassert_equal(aPlan.Update(nothing, NetworkPlan::joinTimeMs), NetworkAction::Search, "while it can");
		zassert_equal(aPlan.Update(searched, 1000U), NetworkAction::StartAccessPoint);
		zassert_equal(aPlan.GetMode(), NetworkMode::AccessPoint);
	}
}

ZTEST_SUITE(network_plan, nullptr, nullptr, nullptr, nullptr, nullptr);

// The chip can't look for networks while it is an access point.
ZTEST(network_plan, test_access_point_without_a_network)
{
	NetworkPlan plan{false};
	zassert_equal(plan.GetMode(), NetworkMode::Starting);
	zassert_equal(plan.Update(nothing, 0U), NetworkAction::Search);
	zassert_equal(plan.Update(nothing, 1000U), NetworkAction::None);
	zassert_equal(plan.GetMode(), NetworkMode::Starting);
	zassert_equal(plan.Update(searched, 1000U), NetworkAction::StartAccessPoint);
	zassert_equal(plan.GetMode(), NetworkMode::AccessPoint);
	zassert_equal(plan.Update(nothing, 10000000U), NetworkAction::None, "there is nothing to try");
}

ZTEST(network_plan, test_goes_on_if_the_search_never_ends)
{
	NetworkPlan plan{false};
	zassert_equal(plan.Update(nothing, 0U), NetworkAction::Search);
	zassert_equal(plan.Update(nothing, NetworkPlan::searchTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(nothing, 1U), NetworkAction::StartAccessPoint);
}

ZTEST(network_plan, test_joins_the_network)
{
	NetworkPlan plan{true};
	zassert_equal(plan.Update(nothing, 0U), NetworkAction::Search);
	zassert_equal(plan.Update(searched, 1000U), NetworkAction::Join);
	zassert_equal(plan.GetMode(), NetworkMode::Joining);
	zassert_equal(plan.Update(nothing, NetworkPlan::joinTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(connected, 1U), NetworkAction::None);
	zassert_equal(plan.GetMode(), NetworkMode::Joined);
	zassert_equal(plan.Update(connected, 100000U), NetworkAction::None);
}

ZTEST(network_plan, test_access_point_if_joining_fails)
{
	NetworkPlan plan{true};
	FailToJoin(plan);
	zassert_equal(plan.Update(nothing, 1000U), NetworkAction::None);
}

ZTEST(network_plan, test_keeps_trying_after_it_has_worked)
{
	NetworkPlan plan{true};
	static_cast<void>(plan.Update(nothing, 0U));
	static_cast<void>(plan.Update(searched, 0U));
	static_cast<void>(plan.Update(connected, 1000U));
	zassert_equal(plan.Update(nothing, 1000U), NetworkAction::Join);
	zassert_equal(plan.GetMode(), NetworkMode::Joining);
	zassert_equal(plan.Update(nothing, NetworkPlan::retryTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(nothing, 1U), NetworkAction::Join);
	zassert_equal(plan.Update(nothing, NetworkPlan::retryTimeMs), NetworkAction::Join);
	zassert_equal(plan.Update(connected, 1000U), NetworkAction::None);
	zassert_equal(plan.GetMode(), NetworkMode::Joined);
}

// After a power failure, the router may take longer to start than the panel.
ZTEST(network_plan, test_tries_the_network_again_later)
{
	NetworkPlan plan{true};
	FailToJoin(plan);
	zassert_equal(plan.Update(nothing, NetworkPlan::quietTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(nothing, 1U), NetworkAction::Join);
	zassert_equal(plan.GetMode(), NetworkMode::Joining);
	zassert_equal(plan.Update(connected, 1000U), NetworkAction::None);
	zassert_equal(plan.GetMode(), NetworkMode::Joined);
}

ZTEST(network_plan, test_has_its_own_network_again_if_that_fails_too)
{
	NetworkPlan plan{true};
	FailToJoin(plan);
	zassert_equal(plan.Update(nothing, NetworkPlan::quietTimeMs), NetworkAction::Join);
	zassert_equal(plan.Update(nothing, NetworkPlan::joinTimeMs), NetworkAction::Search);
	zassert_equal(plan.Update(searched, 1000U), NetworkAction::StartAccessPoint);
	zassert_equal(plan.Update(nothing, NetworkPlan::quietTimeMs), NetworkAction::Join);
}

// That would cut off whoever is correcting the network's password.
ZTEST(network_plan, test_does_not_leave_while_someone_uses_the_page)
{
	NetworkPlan plan{true};
	FailToJoin(plan);
	zassert_equal(plan.Update(nothing, NetworkPlan::quietTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(inUse, 1000U), NetworkAction::None);
	zassert_equal(plan.Update(nothing, NetworkPlan::quietTimeMs - 1U), NetworkAction::None);
	zassert_equal(plan.Update(nothing, 1U), NetworkAction::Join);
}
