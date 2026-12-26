// SPDX-License-Identifier: MIT

#include "service/networkplan.hpp"

#include "machine/countdown.hpp"

namespace Spindle
{
	NetworkPlan::NetworkPlan(bool aHasNetwork)
		: myHasNetwork{aHasNetwork}
	{
	}

	NetworkAction NetworkPlan::Update(bool anIsConnected, std::uint32_t anElapsedMs)
	{
		NetworkAction action{NetworkAction::None};
		myTimeLeftMs = CountDown(myTimeLeftMs, anElapsedMs);
		switch (myStep)
		{
		case Step::Start:
			action = myHasNetwork ? NetworkAction::Join : NetworkAction::StartAccessPoint;
			myStep = myHasNetwork ? Step::Joining : Step::AccessPoint;
			myTimeLeftMs = joinTimeMs;
			break;
		case Step::Joining:
			if (anIsConnected)
			{
				myStep = Step::Joined;
			}
			else if (myTimeLeftMs == 0U)
			{
				action = NetworkAction::StartAccessPoint;
				myStep = Step::AccessPoint;
			}
			else
			{
				// Still trying.
			}
			break;
		case Step::Joined:
			if (!anIsConnected)
			{
				action = NetworkAction::Join;
				myStep = Step::Lost;
				myTimeLeftMs = retryTimeMs;
			}
			break;
		case Step::Lost:
			if (anIsConnected)
			{
				myStep = Step::Joined;
			}
			else if (myTimeLeftMs == 0U)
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
			break;
		}
		return action;
	}

	bool NetworkPlan::IsAccessPoint() const { return myStep == Step::AccessPoint; }
}
