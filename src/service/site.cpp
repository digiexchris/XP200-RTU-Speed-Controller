// SPDX-License-Identifier: MIT

#include "service/site.hpp"

#include "service/saving.hpp"
#include "service/words.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <optional>

namespace Spindle
{
	namespace
	{
		constexpr std::int32_t hexadecimal{16};
		constexpr std::int32_t decimal{10};
		constexpr std::size_t keyLength{16U};
		constexpr std::size_t positionLength{8U};

		// The whole text must be the number.
		template <typename Number>
		std::optional<Number> ParseNumber(std::string_view aText, std::int32_t aBase)
		{
			Number number{0U};
			const std::from_chars_result result{std::from_chars(aText.begin(), aText.end(), number, static_cast<int>(aBase))};
			const bool isValid{(result.ec == std::errc{}) && (result.ptr == aText.end()) && !aText.empty()};
			return isValid ? std::optional<Number>{number} : std::nullopt;
		}

		void WriteKey(std::uint64_t aKey, Sink &aSink)
		{
			for (const std::uint32_t shift : std::array<std::uint32_t, 8U>{56U, 48U, 40U, 32U, 24U, 16U, 8U, 0U})
			{
				WriteHex(aSink, static_cast<std::uint8_t>((aKey >> shift) & 0xFFU));
			}
		}

		void WriteUnsigned(std::uint32_t aNumber, Sink &aSink)
		{
			std::array<char, 12U> digits{}; // enough for any number and the 0 at the end
			static_cast<void>(std::to_chars(digits.begin(), digits.end(), aNumber));
			aSink.Write(std::string_view{digits.data()});
		}

		void WriteField(std::string_view aName, std::int32_t aNumber, Sink &aSink)
		{
			aSink.Write("\"");
			aSink.Write(aName);
			aSink.Write("\":");
			WriteNumber(aSink, aNumber);
			aSink.Write(",");
		}

		void WriteFlag(std::string_view aName, bool anIsSet, Sink &aSink)
		{
			aSink.Write("\"");
			aSink.Write(aName);
			aSink.Write(anIsSet ? "\":true," : "\":false,");
		}

		std::string_view GetAdviceName(Advice anAdvice)
		{
			std::string_view name{};
			switch (anAdvice)
			{
			case Advice::None:
				break;
			case Advice::ReleaseEStop:
				name = "release";
				break;
			case Advice::CheckCable:
				name = "cable";
				break;
			case Advice::TurnOff:
				name = "off";
				break;
			case Advice::Wait:
				name = "wait";
				break;
			case Advice::PressClear:
				name = "clear";
				break;
			}
			return name;
		}

		Status WriteState(Host &aHost, bool anIsNew, Sink &aSink)
		{
			const Snapshot snapshot{aHost.GetBackend().GetSnapshot()};
			const View &view{snapshot.myView};
			aSink.Write("{\"state\":\"");
			aSink.Write(GetName(view.myState));
			aSink.Write("\",\"advice\":\"");
			aSink.Write(GetAdviceName(view.myAdvice));
			aSink.Write("\",");
			WriteField("detail", static_cast<std::int32_t>(view.myDetail), aSink);
			WriteField("speed", view.mySpeed, aSink);
			WriteField("selected", view.mySelectedSpeed, aSink);
			WriteField("percent", static_cast<std::int32_t>(view.mySpeedPercent), aSink);
			WriteField("jog", static_cast<std::int32_t>(view.myJogPercent), aSink);
			WriteField("gear", static_cast<std::int32_t>(snapshot.myGears.mySelected), aSink);
			WriteField("longestPassMs", static_cast<std::int32_t>(snapshot.myLongestPassMs), aSink);
			WriteFlag("connected", view.myIsConnected, aSink);
			WriteFlag("reversed", view.myIsReversed, aSink);
			WriteFlag("manual", view.myIsManual, aSink);
			WriteFlag("restart", snapshot.myIsRestartNeeded, aSink);
			WriteFlag("pending", aHost.GetBackend().GetChanges().myIsPending, aSink);
			WriteFlag("newPassword", anIsNew, aSink);
			aSink.Write("\"version\":\"");
			aSink.Write(aHost.GetVersion());
			aSink.Write("\"}");
			return Status::Done;
		}

		Status Refuse(Status aStatus, std::string_view aReason, Sink &aSink)
		{
			aSink.Write(aReason);
			return aStatus;
		}

		// "PARAMETER,VALUE" lines.
		Status ChangeParameters(Host &aHost, std::string_view aBody, Sink &aSink)
		{
			const std::optional<Changes> changes{ParseChanges(aBody)};
			if (!changes.has_value())
			{
				return Refuse(Status::Refused, "Not understood", aSink);
			}
			return SaveParameters(*changes, aHost.GetBackend(), aSink) ? Status::Done : Status::Refused;
		}

		Status ChangeGears(Host &aHost, std::string_view aBody, Sink &aSink)
		{
			const std::optional<Gears> gears{ParseGears(aBody)};
			const bool isDone{gears.has_value() && aHost.SetGears(*gears)};
			return isDone ? Status::Done : Refuse(Status::Refused, "These gears aren't allowed", aSink);
		}

		Status StorePreferences(Host &aHost, const Preferences &somePreferences, bool anIsAllowed, Sink &aSink)
		{
			if (!anIsAllowed)
			{
				return Refuse(Status::Refused, "A password has 8 to 63 characters, a network's name 32 at most", aSink);
			}
			return aHost.Store(somePreferences) ? Status::Done : Refuse(Status::Refused, "Could not be stored", aSink);
		}

		std::string_view GetModeName(NetworkMode aMode)
		{
			std::string_view name{};
			switch (aMode)
			{
			case NetworkMode::None:
				name = "none";
				break;
			case NetworkMode::Starting:
				name = "starting";
				break;
			case NetworkMode::Joining:
				name = "joining";
				break;
			case NetworkMode::Joined:
				name = "joined";
				break;
			case NetworkMode::AccessPoint:
				name = "access point";
				break;
			}
			return name;
		}

		// How it is connected, its address, and the network that it is set to join.
		Status ShowNetwork(Host &aHost, Sink &aSink)
		{
			const NetworkStatus status{aHost.GetBackend().GetSnapshot().myNetwork};
			aSink.Write(GetModeName(status.myMode));
			aSink.Write("\n");
			WriteAddress(aSink, status);
			aSink.Write("\n");
			aSink.Write(std::string_view{aHost.GetPreferences().myNetwork.data()});
			return Status::Done;
		}

		Status ShowLog(Host &aHost, std::string_view aBody, Sink &aSink)
		{
			const std::optional<std::uint32_t> position{ParseNumber<std::uint32_t>(aBody, decimal)};
			if (!position.has_value())
			{
				return Refuse(Status::Refused, "Not understood", aSink);
			}
			const std::uint32_t next{aHost.ReadLog(*position, aSink)};
			aSink.Write("\n");
			WriteUnsigned(next, aSink);
			return Status::Done;
		}

		// The position in the file as eight hexadecimal digits, then the bytes.
		Status WriteFirmware(Host &aHost, std::string_view aBody, Sink &aSink)
		{
			const std::optional<std::uint32_t> position{(aBody.size() > positionLength) ? ParseNumber<std::uint32_t>(aBody.substr(0U, positionLength), hexadecimal) : std::nullopt};
			const bool isDone{position.has_value() && aHost.WriteFirmware(*position, aBody.substr(positionLength))};
			return isDone ? Status::Done : Refuse(Status::Refused, "This part could not be written", aSink);
		}
	}

	Site::Site(Host &aHost)
		: myHost{&aHost}
	{
	}

	Status Site::Respond(std::string_view aPath, std::string_view aKey, std::string_view aBody, Sink &aSink)
	{
		myHost->NoteUse();
		if (aPath == "/login")
		{
			return LogIn(aBody, aSink);
		}
		constexpr std::uint64_t noKey{0U};
		const std::uint64_t key{(aKey.size() == keyLength) ? ParseNumber<std::uint64_t>(aKey, hexadecimal).value_or(noKey) : noKey};
		if (!mySessions.IsKey(key))
		{
			return Status::LoggedOut;
		}
		const bool isNew{IsPassword(myHost->GetPreferences().myPagePassword, Preferences::defaultPassword)};
		Status status{Status::Done};
		if (aPath == "/logout")
		{
			mySessions.End(key);
		}
		else if (aPath == "/state")
		{
			status = WriteState(*myHost, isNew, aSink);
		}
		else if (aPath == "/log")
		{
			status = ShowLog(*myHost, aBody, aSink);
		}
		else if (aPath == "/run")
		{
			status = RunCommand(aBody, isNew ? Origin::NewPage : Origin::Page, myHost->GetBackend(), aSink) ? Status::Done : Status::Refused;
		}
		else if ((aPath == "/gears") && aBody.empty())
		{
			WriteGears(myHost->GetBackend().GetSnapshot().myGears, aSink);
		}
		else if ((aPath == "/network") && aBody.empty())
		{
			status = ShowNetwork(*myHost, aSink);
		}
		else if (aPath == "/networks")
		{
			myHost->WriteNetworks(aSink);
		}
		else if (aPath == "/password")
		{
			status = ChangePassword(aBody, aSink);
		}
		else if (isNew)
		{
			status = Refuse(Status::Forbidden, "Change the page's password first", aSink);
		}
		else
		{
			status = Change(aPath, aBody, aSink);
		}
		return status;
	}

	Status Site::LogIn(std::string_view aPassword, Sink &aSink)
	{
		const std::uint32_t now{myHost->GetTimeMs()};
		if (!mySessions.MayTry(now))
		{
			return Refuse(Status::TooManyTries, "Too many tries. Wait 30 seconds", aSink);
		}
		if (!IsPassword(myHost->GetPreferences().myPagePassword, aPassword))
		{
			mySessions.NoteWrongPassword(now);
			return Refuse(Status::Forbidden, "Wrong password", aSink);
		}
		StartSession(aSink);
		myHost->NoteLogin();
		return Status::Done;
	}

	void Site::StartSession(Sink &aSink)
	{
		const std::uint64_t key{myHost->MakeKey()};
		mySessions.Start(key);
		WriteKey(key, aSink);
	}

	// "OLD\nNEW". Replies with a new key.
	Status Site::ChangePassword(std::string_view aBody, Sink &aSink)
	{
		std::string_view newPassword{aBody};
		const std::string_view oldPassword{TakeUntil(newPassword, '\n')};
		const std::uint32_t now{myHost->GetTimeMs()};
		Preferences preferences{myHost->GetPreferences()};
		if (!IsIdle())
		{
			return Refuse(Status::NotNow, "Stop the motor first", aSink);
		}
		if (!mySessions.MayTry(now))
		{
			return Refuse(Status::TooManyTries, "Too many tries. Wait 30 seconds", aSink);
		}
		if (!IsPassword(preferences.myPagePassword, oldPassword))
		{
			mySessions.NoteWrongPassword(now);
			return Refuse(Status::Forbidden, "Wrong password", aSink);
		}
		const bool isAllowed{(newPassword != Preferences::defaultPassword) && SetPassword(preferences.myPagePassword, newPassword)};
		const Status status{StorePreferences(*myHost, preferences, isAllowed, aSink)};
		if (status == Status::Done)
		{
			mySessions.EndAll();
			StartSession(aSink);
		}
		return status;
	}

	// What needs the user's own password.
	Status Site::Change(std::string_view aPath, std::string_view aBody, Sink &aSink)
	{
		if (aPath == "/parameters")
		{
			return ChangeParameters(*myHost, aBody, aSink);
		}
		if (aPath == "/gears")
		{
			return ChangeGears(*myHost, aBody, aSink);
		}
		const bool isPreference{(aPath == "/network") || (aPath == "/access-point")};
		const bool isFirmware{(aPath == "/firmware") || (aPath == "/firmware-end")};
		if (!isPreference && !isFirmware && (aPath != "/restart"))
		{
			return Status::Unknown;
		}
		if (!IsIdle())
		{
			return Refuse(Status::NotNow, "Stop the motor first", aSink);
		}
		if (isFirmware && !(myHost->GetBackend().GetSnapshot().myView.myState == State::Setup))
		{
			return Refuse(Status::NotNow, "Only in setup mode", aSink);
		}

		Preferences preferences{myHost->GetPreferences()};
		Status status{Status::Done};
		if (aPath == "/network")
		{
			std::string_view password{aBody};
			const std::string_view name{TakeUntil(password, '\n')};
			const bool isAllowed{SetNetwork(preferences, name, password)};
			status = StorePreferences(*myHost, preferences, isAllowed, aSink);
		}
		else if (aPath == "/access-point")
		{
			const bool isAllowed{SetPassword(preferences.myAccessPointPassword, aBody)};
			status = StorePreferences(*myHost, preferences, isAllowed, aSink);
		}
		else if (aPath == "/firmware")
		{
			status = WriteFirmware(*myHost, aBody, aSink);
		}
		else if (aPath == "/firmware-end")
		{
			status = myHost->FinishFirmware() ? Status::Done : Refuse(Status::Refused, "This is not a complete firmware for this board", aSink);
		}
		else
		{
			myHost->Restart();
		}
		return status;
	}

	bool Site::IsIdle() { return Spindle::IsIdle(myHost->GetBackend().GetSnapshot().myView.myState); }
}
