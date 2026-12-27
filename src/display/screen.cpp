// SPDX-License-Identifier: MIT

#include "display/screen.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <string_view>

namespace Spindle
{
	namespace
	{
		// Adds text to a line that is all zeroes. What doesn't fit is cut off.
		class Writer
		{
		public:
			Writer(char *aLine, std::size_t aLength)
				: myNext{aLine}, myRoomLeft{aLength}
			{
			}

			void AddText(std::string_view aText)
			{
				const std::size_t room{myRoomLeft};
				const std::size_t length{aText.size()};
				myNext = std::copy_n(aText.begin(), std::min(length, room), myNext);
				myRoomLeft = (length < room) ? (room - length) : 0U;
			}

			void AddNumber(std::int32_t aNumber)
			{
				std::array<char, 12U> digits{}; // enough for any number and the 0 at the end
				static_cast<void>(std::to_chars(digits.begin(), digits.end(), aNumber));
				AddText(std::string_view{digits.data()});
			}

		private:
			char *myNext;
			std::size_t myRoomLeft;
		};

		std::string_view GetTitle(const View &aView)
		{
			std::string_view title{};
			switch (aView.myState)
			{
			case State::Interlocked:
				title = "LOCKED";
				break;
			case State::Stopped:
				title = "STOPPED";
				break;
			case State::Holding:
				title = "HOLDING";
				break;
			case State::Running:
				title = aView.myIsReversed ? "REV" : "FWD";
				break;
			case State::Jogging:
				title = aView.myIsReversed ? "JOG REV" : "JOG FWD";
				break;
			case State::Stopping:
				title = "STOPPING";
				break;
			case State::EStopped:
				title = "E-STOP";
				break;
			case State::Alarm:
				title = "ALARM";
				break;
			case State::Disconnected:
				title = "NO DRIVE";
				break;
			case State::Mismatch:
				title = "MISMATCH";
				break;
			case State::Refused:
				title = "REFUSED";
				break;
			case State::ConsoleLost:
				title = "CONSOLE";
				break;
			case State::Setup:
				title = "SETUP";
				break;
			case State::Synchronizing:
				title = "SAVING";
				break;
			case State::SyncFailed:
				title = "FAILED";
				break;
			case State::RestartNeeded:
				title = "RESTART";
				break;
			case State::Raw:
				title = "RAW";
				break;
			}
			return title;
		}

		// Only while the panel isn't locked: then the speed matters.
		bool IsSpeedShown(const View &aView)
		{
			const bool isLocked{(aView.myState == State::Setup) || (aView.myState == State::Synchronizing) || (aView.myState == State::Raw)};
			return aView.myIsConnected && !isLocked;
		}

		std::string_view GetText(Advice anAdvice)
		{
			std::string_view text{};
			switch (anAdvice)
			{
			case Advice::None:
				break;
			case Advice::ReleaseEStop:
				text = "Release it";
				break;
			case Advice::CheckCable:
				text = "Check cable";
				break;
			case Advice::TurnOff:
				text = "Turn to Off";
				break;
			case Advice::Wait:
				text = "Please wait";
				break;
			case Advice::PressClear:
				text = "Press clear";
				break;
			}
			return text;
		}

		// If there is nothing that the operator has to do first.
		void AddDetails(const View &aView, Writer &aFooter)
		{
			switch (aView.myState)
			{
			case State::Stopped:
			case State::Holding:
			case State::Running:
			case State::Stopping:
				aFooter.AddText("Set ");
				aFooter.AddNumber(aView.mySelectedSpeed);
				aFooter.AddText(" rpm");
				break;
			case State::Jogging:
				aFooter.AddText("Jog ");
				aFooter.AddNumber(static_cast<std::int32_t>(aView.myJogPercent));
				aFooter.AddText("%");
				break;
			case State::Setup:
				aFooter.AddText("Motor is off");
				break;
			case State::Synchronizing:
				aFooter.AddText("Please wait");
				break;
			case State::SyncFailed:
				aFooter.AddText("See settings");
				break;
			case State::RestartNeeded:
				aFooter.AddText("Off and on");
				break;
			case State::Interlocked:
			case State::EStopped:
			case State::Alarm:
			case State::Disconnected:
			case State::Mismatch:
			case State::Refused:
			case State::ConsoleLost:
			case State::Raw:
				break;
			}
		}

		// The address, in two halves because it is too long for one line. Or why there is none.
		Screen ComposeNetwork(const NetworkStatus &aStatus)
		{
			Screen screen{};
			Writer title{screen.myTitle.data(), Screen::largeLength};
			Writer value{screen.myValue.data(), Screen::largeLength};
			Writer footer{screen.myFooter.data(), Screen::smallLength};
			const bool isConnected{(aStatus.myMode == NetworkMode::Joined) || (aStatus.myMode == NetworkMode::AccessPoint)};
			if (isConnected && HasAddress(aStatus))
			{
				title.AddNumber(static_cast<std::int32_t>(aStatus.myAddress[0]));
				title.AddText(".");
				title.AddNumber(static_cast<std::int32_t>(aStatus.myAddress[1]));
				title.AddText(".");
				value.AddNumber(static_cast<std::int32_t>(aStatus.myAddress[2]));
				value.AddText(".");
				value.AddNumber(static_cast<std::int32_t>(aStatus.myAddress[3]));
				footer.AddText(std::string_view{aStatus.myName.data()});
			}
			else
			{
				title.AddText((aStatus.myMode == NetworkMode::None) ? "NO WI-FI" : "WI-FI");
				switch (aStatus.myMode)
				{
				case NetworkMode::None:
					break;
				case NetworkMode::Starting:
					footer.AddText("Starting");
					break;
				case NetworkMode::Joining:
					footer.AddText("Joining");
					break;
				case NetworkMode::Joined:
				case NetworkMode::AccessPoint:
					footer.AddText("No address");
					break;
				}
			}
			return screen;
		}

		std::int32_t GetMagnitude(std::int32_t aNumber)
		{
			constexpr std::int32_t max{std::numeric_limits<std::int32_t>::max()};
			const std::int32_t number{(aNumber < -max) ? -max : aNumber};
			return (number < 0) ? -number : number;
		}
	}

	bool operator==(const View &aView, const View &anOther)
	{
		return (aView.mySpeed == anOther.mySpeed) && (aView.mySelectedSpeed == anOther.mySelectedSpeed) &&
			   (aView.mySpeedPercent == anOther.mySpeedPercent) && (aView.myJogPercent == anOther.myJogPercent) && (static_cast<std::uint32_t>(aView.myDetail) == static_cast<std::uint32_t>(anOther.myDetail)) &&
			   (aView.myState == anOther.myState) && (aView.myAdvice == anOther.myAdvice) && (aView.myIsConnected == anOther.myIsConnected) &&
			   (aView.myIsReversed == anOther.myIsReversed) && (aView.myIsManual == anOther.myIsManual) && (aView.myNotice == anOther.myNotice) && (aView.myNetwork == anOther.myNetwork);
	}

	View MakeView(const Machine &aMachine, const DriveStatus &aStatus)
	{
		View view;
		view.mySpeed = static_cast<std::int32_t>(aStatus.mySpeed);
		view.mySelectedSpeed = static_cast<std::int32_t>(aMachine.GetSelectedSpeed());
		view.mySpeedPercent = aMachine.GetSpeedPercent();
		view.myJogPercent = aMachine.GetJogPercent();
		view.myDetail = aMachine.GetDetail();
		view.myState = aMachine.GetState();
		view.myAdvice = aMachine.GetAdvice();
		view.myIsConnected = aStatus.myIsConnected;
		view.myIsReversed = aMachine.IsReversed();
		view.myIsManual = aMachine.IsManual();
		return view;
	}

	Screen Compose(const View &aView)
	{
		if (aView.myNetwork.has_value())
		{
			return ComposeNetwork(*aView.myNetwork);
		}
		Screen screen{};
		Writer title{screen.myTitle.data(), Screen::largeLength};
		title.AddText(GetTitle(aView));

		Writer value{screen.myValue.data(), Screen::largeLength};
		const bool hasDetail{static_cast<std::uint32_t>(aView.myDetail) != 0U};
		if (aView.myState == State::Alarm)
		{
			value.AddNumber(static_cast<std::int32_t>(aView.myDetail));
		}
		else if (aView.myState == State::SyncFailed)
		{
			if (hasDetail)
			{
				value.AddText("Pr");
				value.AddNumber(static_cast<std::int32_t>(aView.myDetail));
			}
		}
		else if (aView.myState == State::RestartNeeded)
		{
			value.AddText("DRIVE");
		}
		else if (IsSpeedShown(aView))
		{
			value.AddNumber(GetMagnitude(aView.mySpeed)); // the title already says which direction
			value.AddText(" rpm");
		}
		else
		{
			// The speed isn't known, or doesn't matter.
		}

		Writer footer{screen.myFooter.data(), Screen::smallLength};
		const std::string_view notice{aView.myNotice.data()};
		if (!notice.empty())
		{
			footer.AddText(notice);
		}
		else if (aView.myIsManual)
		{
			footer.AddText("By console");
		}
		else if ((aView.myState == State::EStopped) && !aView.myIsConnected)
		{
			footer.AddText("No drive");
		}
		else if (aView.myAdvice != Advice::None)
		{
			footer.AddText(GetText(aView.myAdvice));
		}
		else
		{
			AddDetails(aView, footer);
		}
		return screen;
	}
}
