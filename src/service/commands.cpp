// SPDX-License-Identifier: MIT

#include "service/commands.hpp"

#include "machine/countdown.hpp"
#include "service/exchange.hpp"
#include "service/saving.hpp"
#include "service/words.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <numeric>

namespace Spindle
{
	namespace
	{
		constexpr std::uint8_t writeParameterCode{0x06U};
		constexpr std::uint8_t clearAlarmCode{0x43U};
		constexpr std::uint32_t byteBase{256U};
		constexpr std::size_t one{1U};

		// The words of a command. Too many: the count is 0.
		struct Words
		{
			static constexpr std::size_t maxCount{Message::maxLength + 2U};

			std::array<std::string_view, maxCount> myWords{};
			std::size_t myCount{0U};
		};

		Words Split(std::string_view aLine)
		{
			constexpr std::string_view spaces{" \t\r\n"};
			Words words;
			std::string_view rest{aLine};
			std::size_t count{0U};
			bool isDone{false};
			while (!isDone)
			{
				rest.remove_prefix(std::min(rest.find_first_not_of(spaces), rest.size()));
				if (rest.empty())
				{
					isDone = true;
				}
				else if (count < Words::maxCount)
				{
					const std::size_t length{std::min(rest.find_first_of(spaces), rest.size())};
					words.myWords[count] = rest.substr(0U, length);
					++count;
					rest.remove_prefix(length);
				}
				else
				{
					count = 0U;
					isDone = true;
				}
			}
			words.myCount = count;
			return words;
		}

		std::optional<std::uint8_t> ParseHexByte(std::string_view aWord)
		{
			constexpr std::int32_t hexadecimal{16};
			std::uint32_t value{0U};
			const std::from_chars_result result{std::from_chars(aWord.begin(), aWord.end(), value, static_cast<int>(hexadecimal))};
			const bool isValid{(result.ec == std::errc{}) && (result.ptr == aWord.end()) && (value < byteBase)};
			return isValid ? std::optional<std::uint8_t>{static_cast<std::uint8_t>(value)} : std::nullopt;
		}

		void WriteTime(Sink &aSink, std::uint32_t aTimeUs)
		{
			constexpr std::uint32_t tenth{100U};
			constexpr std::uint32_t tenthsPerMs{10U};
			WriteNumber(aSink, static_cast<std::int32_t>((aTimeUs / tenth) / tenthsPerMs));
			aSink.Write(".");
			WriteNumber(aSink, static_cast<std::int32_t>((aTimeUs / tenth) % tenthsPerMs));
			aSink.Write(" ms");
		}

		void WriteValue(Sink &aSink, std::string_view aName, std::int32_t aValue, std::string_view aUnit)
		{
			aSink.Write(aName);
			aSink.Write(": ");
			WriteNumber(aSink, aValue);
			aSink.Write(aUnit);
			aSink.Write("\n");
		}

		void WriteTenths(Sink &aSink, std::int16_t aNumber)
		{
			constexpr std::uint32_t tenths{10U};
			const std::int32_t number{static_cast<std::int32_t>(aNumber)};
			const std::uint32_t magnitude{static_cast<std::uint32_t>((number < 0) ? -number : number)};
			aSink.Write((number < 0) ? "-" : "");
			WriteNumber(aSink, static_cast<std::int32_t>(magnitude / tenths));
			aSink.Write(".");
			WriteNumber(aSink, static_cast<std::int32_t>(magnitude % tenths));
		}

		void ShowNetwork(const NetworkStatus &aStatus, Sink &aSink)
		{
			aSink.Write("Network: ");
			switch (aStatus.myMode)
			{
			case NetworkMode::None:
				aSink.Write("no Wi-Fi");
				break;
			case NetworkMode::Starting:
				aSink.Write("starting");
				break;
			case NetworkMode::Joining:
				aSink.Write("joining ");
				break;
			case NetworkMode::Joined:
				aSink.Write("joined ");
				break;
			case NetworkMode::AccessPoint:
				aSink.Write("its own, ");
				break;
			}
			aSink.Write(std::string_view{aStatus.myName.data()});
			aSink.Write("\n");
			if ((aStatus.myMode == NetworkMode::Joined) || (aStatus.myMode == NetworkMode::AccessPoint))
			{
				aSink.Write(HasAddress(aStatus) ? "Address: http://" : "Address: none yet");
				WriteAddress(aSink, aStatus);
				aSink.Write("\n");
			}
		}

		void WriteContact(Sink &aSink, std::string_view aName, bool anIsClosed)
		{
			aSink.Write(aName);
			aSink.Write(anIsClosed ? ": closed\n" : ": open\n");
		}

		void WritePins(const Pins &somePins, Sink &aSink)
		{
			aSink.Write(somePins.myIsEStopOpen ? "E-stop: open (pressed)\n" : "E-stop: closed (released)\n");
			WriteContact(aSink, "Switch at Fwd", somePins.myIsForwardClosed);
			WriteContact(aSink, "Switch at Rev", somePins.myIsReverseClosed);
			WriteContact(aSink, "Jog forward", somePins.myIsJogForwardClosed);
			WriteContact(aSink, "Jog reverse", somePins.myIsJogReverseClosed);
			WriteContact(aSink, "Hold", somePins.myIsHoldClosed);
			WriteContact(aSink, "Alarm clear", somePins.myIsAlarmClearClosed);
			WriteContact(aSink, "Next gear", somePins.myIsNextGearClosed);
			WriteContact(aSink, "Previous gear", somePins.myIsPreviousGearClosed);
			WriteValue(aSink, "Encoder", somePins.myEncoderCount, "");
		}

		bool ShowInputs(Backend &aBackend, Sink &aSink)
		{
			WritePins(aBackend.GetSnapshot().myPins, aSink);
			return true;
		}

		// The drive comes last, because it may not answer.
		bool ShowStatus(Backend &aBackend, Sink &aSink)
		{
			constexpr std::uint32_t speedAddress{0x00U};
			constexpr std::uint32_t loadAddress{0x09U}; // torque, its peak, current, its peak
			constexpr std::uint32_t setSpeedAddress{0x0EU};
			constexpr std::uint32_t alarmAddress{0x1AU};
			constexpr std::size_t loadCount{4U};
			constexpr std::size_t currentIndex{2U};

			Snapshot snapshot{aBackend.GetSnapshot()};
			snapshot.myView.myNetwork.reset(); // it has lines of its own
			aSink.Write("Panel: ");
			aSink.Write(std::string_view{Compose(snapshot.myView).myTitle.data()});
			aSink.Write("\n");
			WriteValue(aSink, "Longest control pass", static_cast<std::int32_t>(snapshot.myLongestPassMs), " ms");
			ShowNetwork(snapshot.myNetwork, aSink);
			WritePins(snapshot.myPins, aSink);

			const Values speed{Read(aBackend, readStatusCode, speedAddress, one)};
			bool isDone{ExplainValues(speed, aSink)};
			if (isDone)
			{
				WriteValue(aSink, "Speed", static_cast<std::int32_t>(speed.myValues[0]), " rpm");
				const Values setSpeed{Read(aBackend, readStatusCode, setSpeedAddress, one)};
				isDone = ExplainValues(setSpeed, aSink);
				if (isDone)
				{
					WriteValue(aSink, "Set speed", static_cast<std::int32_t>(setSpeed.myValues[0]), " rpm");
				}
			}
			if (isDone)
			{
				const Values load{Read(aBackend, readStatusCode, loadAddress, loadCount)};
				isDone = ExplainValues(load, aSink);
				if (isDone)
				{
					WriteValue(aSink, "Torque", static_cast<std::int32_t>(load.myValues[0]), " %");
					aSink.Write("Current: ");
					WriteTenths(aSink, load.myValues[currentIndex]);
					aSink.Write(" A\n");
				}
			}
			if (isDone)
			{
				const Values alarm{Read(aBackend, readStatusCode, alarmAddress, one)};
				isDone = ExplainValues(alarm, aSink);
				if (isDone)
				{
					WriteValue(aSink, "Alarm code", static_cast<std::int32_t>(alarm.myValues[0]), "");
				}
			}
			return isDone;
		}

		// Many messages in a row make the drive's status less up to date.
		bool IsMotorStopped(Backend &aBackend, Sink &aSink)
		{
			const bool isStopped{IsIdle(aBackend.GetSnapshot().myView.myState)};
			if (!isStopped)
			{
				aSink.Write("Stop the motor first\n");
			}
			return isStopped;
		}

		bool TestLink(Backend &aBackend, Sink &aSink)
		{
			constexpr std::size_t tryCount{20U};
			std::array<std::uint32_t, tryCount> times{};
			auto end{times.begin()};
			for (std::uint32_t i{0U}; i < static_cast<std::uint32_t>(tryCount); ++i)
			{
				Message message;
				message.myCode = readStatusCode;
				PutWord(message, 0U);
				PutWord(message, 1U);
				if (aBackend.Ask(message, *end) == Answer::Reply)
				{
					end = std::next(end);
				}
			}
			const std::uint32_t answerCount{static_cast<std::uint32_t>(std::distance(times.begin(), end))};
			WriteNumber(aSink, static_cast<std::int32_t>(answerCount));
			aSink.Write(" of ");
			WriteNumber(aSink, static_cast<std::int32_t>(tryCount));
			aSink.Write(" answered\n");
			if (answerCount > 0U)
			{
				constexpr std::uint32_t none{0U};
				aSink.Write("Fastest ");
				WriteTime(aSink, *std::min_element(times.begin(), end));
				aSink.Write(", average ");
				WriteTime(aSink, std::accumulate(times.begin(), end, none) / answerCount);
				aSink.Write(", slowest ");
				WriteTime(aSink, *std::max_element(times.begin(), end));
				aSink.Write("\n");
			}
			return end == times.end();
		}

		void Store(const Values &someValues, std::size_t aFirst, std::size_t aCount, ParameterSet &someParameters)
		{
			if (someValues.myIsValid)
			{
				static_cast<void>(std::copy_n(someValues.myValues.begin(), aCount, std::next(someParameters.begin(), static_cast<std::ptrdiff_t>(aFirst))));
			}
		}

		// Returns false if the drive doesn't answer.
		bool ReadBlock(Backend &aBackend, std::size_t aFirst, ParameterSet &someParameters)
		{
			const Values values{Read(aBackend, readParametersCode, static_cast<std::uint32_t>(aFirst), maxValueCount)};
			const bool isAnswered{values.myAnswer == Answer::Reply};
			Store(values, aFirst, maxValueCount, someParameters);
			if (isAnswered && !values.myIsValid)
			{
				// The drive refuses the whole block if it has one that can't be read.
				std::array<std::size_t, maxValueCount> numbers{};
				std::iota(numbers.begin(), numbers.end(), aFirst);
				for (const std::size_t number : numbers)
				{
					Store(Read(aBackend, readParametersCode, static_cast<std::uint32_t>(number), one), number, one, someParameters);
				}
			}
			return isAnswered;
		}

		// Returns false if the drive doesn't answer.
		bool ReadAll(Backend &aBackend, Sink &aSink, ParameterSet &someParameters)
		{
			constexpr std::size_t blockCount{parameterCount / maxValueCount};
			static_assert((blockCount * maxValueCount) == parameterCount);
			constexpr std::uint32_t maxSilenceCount{3U};
			std::uint32_t silenceCount{0U};
			for (std::uint32_t block{0U}; block < static_cast<std::uint32_t>(blockCount); ++block)
			{
				if (silenceCount < maxSilenceCount)
				{
					const bool isAnswered{ReadBlock(aBackend, static_cast<std::size_t>(block) * maxValueCount, someParameters)};
					silenceCount = isAnswered ? 0U : (silenceCount + 1U);
				}
			}
			const bool isDone{silenceCount < maxSilenceCount};
			if (!isDone)
			{
				aSink.Write("The drive doesn't answer\n");
			}
			return isDone;
		}

		std::int32_t CountRead(const ParameterSet &someParameters)
		{
			return static_cast<std::int32_t>(std::count_if(someParameters.begin(), someParameters.end(), [](const std::optional<std::int16_t> &aParameter)
														   { return aParameter.has_value(); }));
		}

		bool ShowParameters(Backend &aBackend, Sink &aSink)
		{
			ParameterSet parameters{};
			const bool isDone{ReadAll(aBackend, aSink, parameters)};
			if (isDone)
			{
				for (std::uint32_t number{0U}; number < static_cast<std::uint32_t>(parameterCount); ++number)
				{
					const std::optional<std::int16_t> parameter{parameters[static_cast<std::size_t>(number)]};
					if (parameter.has_value())
					{
						WriteParameterName(aSink, static_cast<std::int32_t>(number));
						aSink.Write(" ");
						WriteNumber(aSink, static_cast<std::int32_t>(parameter.value()));
						aSink.Write("\n");
					}
				}
				WriteNumber(aSink, CountRead(parameters));
				aSink.Write(" of ");
				WriteNumber(aSink, static_cast<std::int32_t>(parameterCount));
				aSink.Write(" could be read\n");
			}
			return isDone;
		}

		// What the README tells the user to set.
		struct Expected
		{
			std::int16_t myValue;
			std::uint8_t myParameter;
			bool myIsMaximum;
		};

		bool CheckSettings(Backend &aBackend, Sink &aSink)
		{
			constexpr std::array<Expected, 17U> settings{{{1, 4U, false}, {1, 25U, false}, {1200, 61U, true}, {0, 98U, false}, {-15, 100U, false}, {0, 120U, false}, {0, 121U, false}, {0, 122U, false}, {0, 123U, false}, {0, 124U, false}, {0, 136U, false}, {10, 160U, false}, {0, 162U, false}, {0, 164U, false}, {1, 181U, false}, {2, 182U, false}, {1, 183U, false}}};
			ParameterSet parameters{};
			bool isRight{ReadAll(aBackend, aSink, parameters)};
			if (isRight)
			{
				for (const Expected &setting : settings)
				{
					const std::optional<std::int16_t> value{parameters[static_cast<std::size_t>(setting.myParameter)]};
					const bool isSettingRight{value.has_value() && (setting.myIsMaximum ? (value.value() <= setting.myValue) : (value.value() == setting.myValue))};
					if (!isSettingRight)
					{
						isRight = false;
						WriteParameterName(aSink, static_cast<std::int32_t>(setting.myParameter));
						if (value.has_value())
						{
							aSink.Write(" is ");
							WriteNumber(aSink, static_cast<std::int32_t>(value.value()));
						}
						else
						{
							aSink.Write(" can't be read");
						}
						aSink.Write(", should be ");
						WriteNumber(aSink, static_cast<std::int32_t>(setting.myValue));
						aSink.Write(setting.myIsMaximum ? " or less\n" : "\n");
					}
				}
				if (isRight)
				{
					aSink.Write("All settings are right\n");
				}
			}
			return isRight;
		}

		bool ReadSome(const Words &someWords, std::uint8_t aCode, Backend &aBackend, Sink &aSink)
		{
			constexpr std::int32_t maxAddress{65535};
			constexpr std::size_t countIndex{2U};
			const std::optional<std::int32_t> address{ParseNumber(someWords.myWords[1], 0, maxAddress)};
			const std::optional<std::int32_t> count{(someWords.myCount > countIndex) ? ParseNumber(someWords.myWords[countIndex], 1, static_cast<std::int32_t>(maxValueCount)) : std::optional<std::int32_t>{1}};
			if (!address.has_value() || !count.has_value())
			{
				aSink.Write("Give an address, and then a count from 1 to 8 if you want more than one\n");
				return false;
			}
			const std::size_t valueCount{static_cast<std::size_t>(count.value())};
			const Values values{Read(aBackend, aCode, static_cast<std::uint32_t>(address.value()), valueCount)};
			const bool isDone{ExplainValues(values, aSink)};
			std::uint32_t number{static_cast<std::uint32_t>(address.value())};
			for (std::uint32_t i{0U}; i < static_cast<std::uint32_t>(maxValueCount); ++i)
			{
				if (isDone && (i < static_cast<std::uint32_t>(valueCount)))
				{
					const std::int16_t value{values.myValues[static_cast<std::size_t>(i)]};
					const std::uint32_t bits{static_cast<std::uint32_t>(static_cast<std::uint16_t>(value))};
					WriteNumber(aSink, static_cast<std::int32_t>(number));
					aSink.Write(": ");
					WriteNumber(aSink, static_cast<std::int32_t>(value));
					aSink.Write(" (0x");
					WriteHex(aSink, static_cast<std::uint8_t>(bits / byteBase));
					WriteHex(aSink, static_cast<std::uint8_t>(bits % byteBase));
					aSink.Write(")\n");
					number = CountUp(number);
				}
			}
			return isDone;
		}

		bool SendAndExplain(Message &aMessage, Backend &aBackend, Sink &aSink)
		{
			std::uint32_t timeUs{0U};
			const Answer answer{aBackend.Ask(aMessage, timeUs)};
			const bool isDone{Explain(answer, aMessage, aSink)};
			if (isDone)
			{
				aSink.Write("Done\n");
			}
			return isDone;
		}

		bool WriteOne(const Words &someWords, Backend &aBackend, Sink &aSink)
		{
			constexpr std::int32_t maxAddress{65535};
			constexpr std::int32_t minValue{-32768};
			constexpr std::int32_t maxValue{65535};
			constexpr std::size_t valueIndex{2U};
			const std::optional<std::int32_t> address{ParseNumber(someWords.myWords[1], 0, maxAddress)};
			const std::optional<std::int32_t> value{ParseNumber(someWords.myWords[valueIndex], minValue, maxValue)};
			if (!address.has_value() || !value.has_value())
			{
				aSink.Write("Give a parameter and a value\n");
				return false;
			}
			Message message;
			message.myCode = writeParameterCode;
			PutWord(message, static_cast<std::uint32_t>(address.value()));
			PutWord(message, static_cast<std::uint32_t>(value.value()));
			return SendAndExplain(message, aBackend, aSink);
		}

		bool ClearAlarm(Backend &aBackend, Sink &aSink)
		{
			Message message;
			message.myCode = clearAlarmCode;
			return SendAndExplain(message, aBackend, aSink);
		}

		bool SetOne(const Words &someWords, Backend &aBackend, Sink &aSink)
		{
			constexpr std::int32_t maxParameter{65535};
			constexpr std::int32_t minValue{-32768};
			constexpr std::int32_t maxValue{32767};
			constexpr std::size_t valueIndex{2U};
			const std::optional<std::int32_t> parameter{ParseNumber(someWords.myWords[1], 0, maxParameter)};
			const std::optional<std::int32_t> value{ParseNumber(someWords.myWords[valueIndex], minValue, maxValue)};
			if (!parameter.has_value() || !value.has_value())
			{
				aSink.Write("Give a parameter and a value\n");
				return false;
			}
			Changes changes;
			changes.myChanges[0].myParameter = static_cast<std::uint16_t>(parameter.value());
			changes.myChanges[0].myConfig = static_cast<std::int16_t>(value.value());
			changes.myCount = 1U;
			return SaveParameters(changes, aBackend, aSink);
		}

		constexpr std::int16_t noValue{0};

		// Gives an order and says what became of it.
		bool GiveOrder(Order anOrder, std::int16_t aValue, std::string_view aSuccess, std::string_view aFailure, Backend &aBackend, Sink &aSink)
		{
			const bool isDone{aBackend.Give(anOrder, aValue)};
			aSink.Write(isDone ? aSuccess : aFailure);
			return isDone;
		}

		bool SetSetup(const Words &someWords, Backend &aBackend, Sink &aSink)
		{
			const std::string_view word{someWords.myWords[1]};
			bool isDone{false};
			if (word == "on")
			{
				isDone = GiveOrder(Order::StartSetup, noValue, "Setup mode is on. The motor can't run.\n", "Turn the switch to Off first, and wait until the motor has stopped\n", aBackend, aSink);
			}
			else if (word == "off")
			{
				isDone = GiveOrder(Order::StopSetup, noValue, "Setup mode is off\n", "The panel doesn't answer\n", aBackend, aSink);
			}
			else
			{
				aSink.Write("Use: setup on, or: setup off\n");
			}
			return isDone;
		}

		bool SetManual(const Words &someWords, Backend &aBackend, Sink &aSink)
		{
			constexpr std::string_view failure{"Not possible now: the motor is in use, the e-stop is pressed, or something else has to be done first\n"};
			const std::string_view word{someWords.myWords[1]};
			bool isDone{false};
			if (word == "on")
			{
				isDone = GiveOrder(Order::StartManual, noValue, "Manual mode is on. Start the motor with: run PERCENT. The panel's controls do nothing now, except the e-stop.\nThe motor stops if nobody types anything for 30 seconds.\n", failure, aBackend, aSink);
			}
			else if (word == "raw")
			{
				isDone = GiveOrder(Order::StartRaw, noValue, "Raw mode is on. The drive only gets your own messages now, and the panel's controls do nothing, except the e-stop.\nThe motor stops if nobody types anything for 30 seconds.\n", failure, aBackend, aSink);
			}
			else if (word == "off")
			{
				isDone = GiveOrder(Order::StopManual, noValue, "Manual mode is off. The panel works again once its switch is at Off.\n", "The panel doesn't answer\n", aBackend, aSink);
			}
			else
			{
				aSink.Write("Use: manual on, manual raw, or: manual off\n");
			}
			return isDone;
		}

		bool RunMotor(const Words &someWords, Backend &aBackend, Sink &aSink)
		{
			constexpr std::int32_t maxPercent{100};
			const std::optional<std::int32_t> percent{ParseNumber(someWords.myWords[1], -maxPercent, maxPercent)};
			if (!percent.has_value())
			{
				aSink.Write("Give the speed in percent, from -100 to 100\n");
				return false;
			}
			return GiveOrder(Order::Run, static_cast<std::int16_t>(percent.value()), "Running\n", "Only in manual mode. Turn it on with: manual on\n", aBackend, aSink);
		}

		bool SendRaw(const Words &someWords, Backend &aBackend, Sink &aSink)
		{
			Message message;
			// Without the command itself. There is at least the function code.
			const auto first{std::next(someWords.myWords.begin())};
			const auto last{std::next(someWords.myWords.begin(), static_cast<std::ptrdiff_t>(someWords.myCount))};
			const auto toByte{[](std::string_view aWord) -> std::uint8_t
							  { return ParseHexByte(aWord).value_or(0U); }};
			const bool isValid{std::all_of(first, last, [](std::string_view aWord)
										   { return ParseHexByte(aWord).has_value(); })};
			message.myCode = toByte(*first);
			const auto end{std::transform(std::next(first), last, message.myData.begin(), toByte)};
			message.myLength = static_cast<std::uint8_t>(std::distance(message.myData.begin(), end));
			if (!isValid)
			{
				aSink.Write("Give the function code and the data as bytes in hexadecimal\n");
				return false;
			}
			std::uint32_t timeUs{0U};
			const Answer answer{aBackend.Ask(message, timeUs)};
			if (answer != Answer::Reply)
			{
				return Explain(answer, message, aSink);
			}
			aSink.Write("Reply: ");
			WriteHex(aSink, message.myCode);
			static_cast<void>(std::for_each(message.myData.begin(), std::next(message.myData.begin(), static_cast<std::ptrdiff_t>(message.myLength)), [&aSink](std::uint8_t aByte)
											{
				aSink.Write(" ");
				WriteHex(aSink, aByte); }));
			aSink.Write(" (");
			WriteTime(aSink, timeUs);
			aSink.Write(")\n");
			return !IsRefusal(message);
		}

		enum class Name : std::uint8_t
		{
			Help,
			Status,
			Inputs,
			Link,
			Params,
			Check,
			Read,
			State,
			Changes,
			Setup,
			Set,
			Retry,
			Undo,
			Keep,
			Restarted,
			Manual,
			Run,
			Stop,
			Write,
			Clear,
			Raw
		};

		struct Description
		{
			std::string_view myWord;
			std::string_view myHelp;
			std::size_t myMinCount{0U}; // of words, with the command itself
			std::size_t myMaxCount{0U};
			Name myName{Name::Help};
			Origin myAccess{Origin::Console}; // the least trusted one that may use it
			bool myIsLong{false};
		};

		const std::array<Description, 21U> descriptions{{
			{"help", "this list", 1U, 1U, Name::Help, Origin::NewPage, false},
			{"status", "the network, the switch and buttons, and what the drive is doing", 1U, 1U, Name::Status, Origin::NewPage, false},
			{"inputs", "the panel's contacts and encoder, to check the wiring", 1U, 1U, Name::Inputs, Origin::NewPage, false},
			{"link", "send 20 messages and time the replies", 1U, 1U, Name::Link, Origin::NewPage, true},
			{"params", "all of the drive's parameters", 1U, 1U, Name::Params, Origin::NewPage, true},
			{"check", "compare the drive's settings with the README", 1U, 1U, Name::Check, Origin::NewPage, true},
			{"read", "ADDRESS [COUNT]: read parameters", 2U, 3U, Name::Read, Origin::NewPage, false},
			{"state", "ADDRESS [COUNT]: read status values", 2U, 3U, Name::State, Origin::NewPage, false},
			{"changes", "new parameters that the drive doesn't have yet", 1U, 1U, Name::Changes, Origin::NewPage, false},
			{"setup", "on|off: keep the motor off, to change settings", 2U, 2U, Name::Setup, Origin::Page, false},
			{"set", "PARAMETER VALUE: save a parameter in the drive", 3U, 3U, Name::Set, Origin::Page, false},
			{"retry", "try again to save what the drive didn't take", 1U, 1U, Name::Retry, Origin::Page, false},
			{"undo", "give the drive its old values back instead", 1U, 1U, Name::Undo, Origin::Page, false},
			{"keep", "leave the drive as it is instead", 1U, 1U, Name::Keep, Origin::Page, false},
			{"restarted", "say that the drive has been switched off and on, if the panel didn't notice", 1U, 1U, Name::Restarted, Origin::Page, false},
			{"manual", "on|raw|off: take the controls from the panel; raw: only send messages by hand", 2U, 2U, Name::Manual, Origin::Console, false},
			{"run", "PERCENT: run the motor, negative for reverse, in manual mode", 2U, 2U, Name::Run, Origin::Console, false},
			{"stop", "stop the motor, in manual mode", 1U, 1U, Name::Stop, Origin::Console, false},
			{"write", "PARAMETER VALUE: set a parameter until the drive loses power, in raw mode", 3U, 3U, Name::Write, Origin::Console, false},
			{"clear", "clear the drive's alarm, in raw mode", 1U, 1U, Name::Clear, Origin::Console, false},
			{"raw", "CODE [DATA...]: send any bytes, in hexadecimal", 2U, Words::maxCount, Name::Raw, Origin::Console, false},
		}};

		bool MayUse(Origin anOrigin, const Description &aDescription)
		{
			return static_cast<std::uint32_t>(anOrigin) <= static_cast<std::uint32_t>(aDescription.myAccess);
		}

		bool ShowHelp(Origin anOrigin, Sink &aSink)
		{
			for (const Description &description : descriptions)
			{
				if (MayUse(anOrigin, description))
				{
					aSink.Write(description.myWord);
					aSink.Write(" - ");
					aSink.Write(description.myHelp);
					aSink.Write("\n");
				}
			}
			return true;
		}

		bool Run(const Description &aDescription, const Words &someWords, Origin anOrigin, Backend &aBackend, Sink &aSink)
		{
			bool isDone{false};
			switch (aDescription.myName)
			{
			case Name::Help:
				isDone = ShowHelp(anOrigin, aSink);
				break;
			case Name::Status:
				isDone = ShowStatus(aBackend, aSink);
				break;
			case Name::Inputs:
				isDone = ShowInputs(aBackend, aSink);
				break;
			case Name::Link:
				isDone = TestLink(aBackend, aSink);
				break;
			case Name::Params:
				isDone = ShowParameters(aBackend, aSink);
				break;
			case Name::Check:
				isDone = CheckSettings(aBackend, aSink);
				break;
			case Name::Read:
				isDone = ReadSome(someWords, readParametersCode, aBackend, aSink);
				break;
			case Name::State:
				isDone = ReadSome(someWords, readStatusCode, aBackend, aSink);
				break;
			case Name::Changes:
				isDone = ShowChanges(aBackend, aSink);
				break;
			case Name::Setup:
				isDone = SetSetup(someWords, aBackend, aSink);
				break;
			case Name::Set:
				isDone = SetOne(someWords, aBackend, aSink);
				break;
			case Name::Retry:
				isDone = FinishChanges(Way::Retry, aBackend, aSink);
				break;
			case Name::Undo:
				isDone = FinishChanges(Way::Undo, aBackend, aSink);
				break;
			case Name::Keep:
				isDone = FinishChanges(Way::Keep, aBackend, aSink);
				break;
			case Name::Restarted:
				isDone = GiveOrder(Order::ConfirmRestart, noValue, "The motor can run again\n", "The drive doesn't have to restart\n", aBackend, aSink);
				break;
			case Name::Manual:
				isDone = SetManual(someWords, aBackend, aSink);
				break;
			case Name::Run:
				isDone = RunMotor(someWords, aBackend, aSink);
				break;
			case Name::Stop:
				isDone = GiveOrder(Order::Run, noValue, "Stopping\n", "Only in manual mode. Otherwise, use the panel's switch\n", aBackend, aSink);
				break;
			case Name::Write:
				isDone = WriteOne(someWords, aBackend, aSink);
				break;
			case Name::Clear:
				isDone = ClearAlarm(aBackend, aSink);
				break;
			case Name::Raw:
				isDone = SendRaw(someWords, aBackend, aSink);
				break;
			}
			return isDone;
		}
	}

	bool RunCommand(std::string_view aLine, Origin anOrigin, Backend &aBackend, Sink &aSink)
	{
		const Words words{Split(aLine)};
		const std::string_view word{words.myWords[0]};
		const auto description{std::find_if(descriptions.begin(), descriptions.end(), [word](const Description &aDescription)
											{ return aDescription.myWord == word; })};
		bool isDone{false};
		if (description == descriptions.end())
		{
			aSink.Write("Unknown command. Try: help\n");
		}
		else if (!MayUse(anOrigin, *description))
		{
			aSink.Write((description->myAccess == Origin::Page) ? "Change the page's password first\n" : "Only on the USB console\n");
		}
		else if ((words.myCount < description->myMinCount) || (words.myCount > description->myMaxCount))
		{
			aSink.Write("Use: ");
			aSink.Write(description->myWord);
			aSink.Write(" ");
			aSink.Write(description->myHelp);
			aSink.Write("\n");
		}
		else if (!description->myIsLong || IsMotorStopped(aBackend, aSink))
		{
			isDone = Run(*description, words, anOrigin, aBackend, aSink);
		}
		else
		{
			// Already explained.
		}
		return isDone;
	}
}
