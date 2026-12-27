// SPDX-License-Identifier: MIT

#include "service/networkplan.hpp"

#include "machine/countdown.hpp"

namespace Spindle
{
	NetworkPlan::NetworkPlan(bool aHasNetwork)
		: myHasNetwork{aHasNetwork}, myIsJoinNext{aHasNetwork}
	{
	}

	NetworkAction NetworkPlan::Update(const NetworkEvents &someEvents, std::uint32_t anElapsedMs)
	{
		NetworkAction action{NetworkAction::None};
		myTimeLeftMs = CountDown(myTimeLeftMs, anElapsedMs);
		const bool isTimeUp{myTimeLeftMs == 0U};
		switch (myStep)
		{
		case Step::Start:
			action = Search();
			break;
		case Step::Searching:
			if (someEvents.myIsSearched || isTimeUp)
			{
				action = myIsJoinNext ? Join() : StartAccessPoint();
			}
			break;
		case Step::Joining:
			if (someEvents.myIsConnected)
			{
				myStep = Step::Joined;
			}
			else if (isTimeUp)
			{
				action = Search();
			}
			else
			{
				// Still trying.
			}
			break;
		case Step::Joined:
			if (!someEvents.myIsConnected)
			{
				action = NetworkAction::Join;
				myStep = Step::Lost;
				myTimeLeftMs = retryTimeMs;
			}
			break;
		case Step::Lost:
			if (someEvents.myIsConnected)
			{
				myStep = Step::Joined;
			}
			else if (isTimeUp)
			{
				action = NetworkAction::Join;
				myTimeLeftMs = retryTimeMs;
			}
			else
			{
				// Still trying.
			}
			break;
		case Step::AccessPoint:
			if (someEvents.myIsInUse)
			{
				myTimeLeftMs = quietTimeMs;
			}
			else if (myHasNetwork && isTimeUp)
			{
				action = Join();
			}
			else
			{
				// Someone may still want to use it.
			}
			break;
		}
		return action;
	}

	NetworkAction NetworkPlan::Search()
	{
		myStep = Step::Searching;
		myTimeLeftMs = searchTimeMs;
		return NetworkAction::Search;
	}

	NetworkAction NetworkPlan::Join()
	{
		myStep = Step::Joining;
		myTimeLeftMs = joinTimeMs;
		myIsJoinNext = false;
		return NetworkAction::Join;
	}

	NetworkAction NetworkPlan::StartAccessPoint()
	{
		myStep = Step::AccessPoint;
		myTimeLeftMs = quietTimeMs;
		return NetworkAction::StartAccessPoint;
	}

	NetworkMode NetworkPlan::GetMode() const
	{
		NetworkMode mode{NetworkMode::Starting};
		switch (myStep)
		{
		case Step::Start:
		case Step::Searching:
			break;
		case Step::Joining:
		case Step::Lost:
			mode = NetworkMode::Joining;
			break;
		case Step::Joined:
			mode = NetworkMode::Joined;
			break;
		case Step::AccessPoint:
			mode = NetworkMode::AccessPoint;
			break;
		}
		return mode;
	}
}
