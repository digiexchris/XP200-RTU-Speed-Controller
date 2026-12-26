// SPDX-License-Identifier: MIT

#include "service/saving.hpp"

#include "control/settings.hpp"
#include "service/exchange.hpp"
#include "service/parameters.hpp"
#include "service/words.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace Spindle
{
	namespace
	{
		constexpr std::int16_t noValue{0};

		auto GetEnd(const Changes &someChanges) { return std::next(someChanges.myChanges.begin(), static_cast<std::ptrdiff_t>(someChanges.myCount)); }

		// The caller checks that there is room.
		void Add(Changes &aList, const Change &aChange)
		{
			const std::size_t count{static_cast<std::size_t>(aList.myCount)};
			aList.myChanges[count] = aChange;
			aList.myCount = static_cast<std::uint8_t>(count + 1U);
		}

		void WriteName(std::uint16_t aParameter, Sink &aSink) { WriteParameterName(aSink, static_cast<std::int32_t>(aParameter)); }

		// Returns what is wrong with a change, or nothing.
		std::string_view FindProblem(const Change &aChange, std::ptrdiff_t aRepeatCount)
		{
			std::string_view problem{};
			if (!IsWritable(aChange.myParameter))
			{
				problem = " can't be changed\n";
			}
			else if (IsControlled(aChange.myParameter))
			{
				problem = " is set by the panel itself\n";
			}
			else if (!IsSafe(aChange.myParameter, aChange.myConfig))
			{
				problem = " can't have that value: the e-stop, the panel or the link might stop working\n";
			}
			else if (aRepeatCount > 1)
			{
				problem = " is in the list more than once\n";
			}
			else
			{
				// It is all right.
			}
			return problem;
		}

		bool AreAllowed(const Changes &someChanges, Sink &aSink)
		{
			const auto end{GetEnd(someChanges)};
			bool isAllowed{someChanges.myCount > 0U};
			if (!isAllowed)
			{
				aSink.Write("There is nothing to save\n");
			}
			auto change{someChanges.myChanges.begin()};
			while (change != end)
			{
				const std::uint16_t parameter{change->myParameter};
				const std::ptrdiff_t repeatCount{std::count_if(someChanges.myChanges.begin(), end, [parameter](const Change &anOther)
															   { return static_cast<std::uint32_t>(anOther.myParameter) == static_cast<std::uint32_t>(parameter); })};
				const std::string_view problem{FindProblem(*change, repeatCount)};
				if (!problem.empty())
				{
					WriteName(parameter, aSink);
					aSink.Write(problem);
					isAllowed = false;
				}
				change = std::next(change);
			}
			return isAllowed;
		}

		Values ReadOne(std::uint16_t aParameter, Backend &aBackend)
		{
			constexpr std::size_t one{1U};
			return Read(aBackend, readParametersCode, static_cast<std::uint32_t>(aParameter), one);
		}

		// Leaves out what the drive has already. Returns nothing if the drive can't be read.
		std::optional<Changes> FindDifferences(const Changes &someChanges, Backend &aBackend, Sink &aSink)
		{
			const Changes none;
			std::optional<Changes> differences{none};
			const auto end{GetEnd(someChanges)};
			auto change{someChanges.myChanges.begin()};
			while ((change != end) && differences.has_value())
			{
				const Values values{ReadOne(change->myParameter, aBackend)};
				if (!values.myIsValid)
				{
					if (values.myAnswer == Answer::Reply)
					{
						WriteName(change->myParameter, aSink);
						aSink.Write(": ");
					}
					if (!ExplainValues(values, aSink))
					{
						differences.reset();
					}
				}
				else if (values.myValues[0] != change->myConfig)
				{
					Add(differences.value(), Change{change->myParameter, change->myConfig, values.myValues[0]});
				}
				else
				{
					// The drive has it already.
				}
				change = std::next(change);
			}
			return differences;
		}

		bool Start(const Changes &someChanges, Backend &aBackend, Sink &aSink)
		{
			const bool isStarted{aBackend.Save(someChanges)};
			aSink.Write(isStarted ? "Saving. The motor can't run until the drive has everything.\n" : "The panel can't do that now, so nothing was changed\n");
			return isStarted;
		}

		// The new values become what the drive has now. Without the ones that can't be read.
		std::optional<Changes> TakeFromDrive(const Changes &someChanges, Backend &aBackend, Sink &aSink)
		{
			std::optional<Changes> kept{someChanges};
			kept.value().myCount = 0U;
			const auto end{GetEnd(someChanges)};
			auto change{someChanges.myChanges.begin()};
			while ((change != end) && kept.has_value())
			{
				const Values values{ReadOne(change->myParameter, aBackend)};
				if (values.myIsValid)
				{
					Add(kept.value(), Change{change->myParameter, values.myValues[0], change->myBefore});
				}
				else if (values.myAnswer != Answer::Reply)
				{
					if (!ExplainValues(values, aSink))
					{
						kept.reset();
					}
				}
				else
				{
					// The drive doesn't have this parameter.
				}
				change = std::next(change);
			}
			return kept;
		}

		bool Forget(Backend &aBackend, Sink &aSink)
		{
			const bool isDone{aBackend.Give(Order::ForgetChanges, noValue)};
			aSink.Write(isDone ? "The drive keeps its values, but may lose the new ones when it is switched off\n" : "The panel doesn't answer\n");
			return isDone;
		}
	}

	std::optional<Changes> ParseChanges(std::string_view aText)
	{
		constexpr std::int32_t maxParameter{65535};
		constexpr std::int32_t minValue{-32768};
		constexpr std::int32_t maxValue{32767};
		const Changes none;
		std::optional<Changes> changes{none};
		std::string_view rest{aText};
		bool isValid{!rest.empty()};
		while (isValid && !rest.empty())
		{
			std::string_view line{TakeUntil(rest, '\n')};
			const std::optional<std::int32_t> parameter{ParseNumber(TakeUntil(line, ','), 0, maxParameter)};
			const std::optional<std::int32_t> value{ParseNumber(line, minValue, maxValue)};
			isValid = parameter.has_value() && value.has_value() && (static_cast<std::size_t>(changes.value().myCount) < Changes::maxCount);
			if (isValid)
			{
				Add(changes.value(), Change{static_cast<std::uint16_t>(parameter.value()), static_cast<std::int16_t>(value.value()), 0});
			}
		}
		if (!isValid)
		{
			changes.reset();
		}
		return changes;
	}

	bool SaveParameters(const Changes &someChanges, Backend &aBackend, Sink &aSink)
	{
		if (!AreAllowed(someChanges, aSink))
		{
			return false;
		}
		const State state{aBackend.GetSnapshot().myView.myState};
		if (!aBackend.Give(Order::StartSetup, noValue))
		{
			aSink.Write((state == State::SyncFailed) ? "First decide what to do with the last changes\n" : "Turn the switch to Off first, and wait until the motor has stopped\n");
			return false;
		}

		std::optional<Changes> differences{FindDifferences(someChanges, aBackend, aSink)};
		bool isDone{false};
		bool isStarted{false};
		if (differences.has_value())
		{
			if (differences.value().myCount == 0U)
			{
				aSink.Write("The drive has these values already\n");
				isDone = true;
			}
			else
			{
				// If the drive doesn't have it, someone has to say when it has restarted.
				const Values marker{ReadOne(markerParameter, aBackend)};
				differences.value().myMarker = marker.myValues[0];
				isDone = Start(differences.value(), aBackend, aSink);
				isStarted = isDone;
			}
		}
		if (!isStarted && (state != State::Setup) && !aBackend.Give(Order::StopSetup, noValue))
		{
			aSink.Write("Setup mode is still on. It ends by itself after a minute\n");
		}
		return isDone;
	}

	bool FinishChanges(Way aWay, Backend &aBackend, Sink &aSink)
	{
		std::optional<Changes> changes{aBackend.GetChanges()};
		const View view{aBackend.GetSnapshot().myView};
		if (!changes.value().myIsPending || (view.myState != State::SyncFailed))
		{
			aSink.Write("There are no changes that the drive didn't take\n");
			return false;
		}
		bool isForgotten{false};
		switch (aWay)
		{
		case Way::Retry:
			break;
		case Way::Undo:
			for (Change &change : changes.value().myChanges)
			{
				change.myConfig = change.myBefore;
			}
			break;
		case Way::Keep:
			// Without a parameter, it is the storing that failed. That would only fail again.
			isForgotten = view.myDetail == 0U;
			if (!isForgotten)
			{
				changes = TakeFromDrive(changes.value(), aBackend, aSink);
				isForgotten = changes.has_value() && (changes.value().myCount == 0U);
			}
			break;
		}
		bool isDone{false};
		if (isForgotten)
		{
			isDone = Forget(aBackend, aSink);
		}
		else if (changes.has_value())
		{
			changes.value().myIsResumed = true;
			isDone = Start(changes.value(), aBackend, aSink);
		}
		else
		{
			// The drive doesn't answer.
		}
		return isDone;
	}

	bool ShowChanges(Backend &aBackend, Sink &aSink)
	{
		const Changes changes{aBackend.GetChanges()};
		if (!changes.myIsPending)
		{
			aSink.Write("No changes are waiting\n");
			return true;
		}
		aSink.Write("Parameter Config Drive\n");
		const auto end{GetEnd(changes)};
		auto change{changes.myChanges.begin()};
		while (change != end)
		{
			const Values values{ReadOne(change->myParameter, aBackend)};
			WriteName(change->myParameter, aSink);
			aSink.Write(" ");
			WriteNumber(aSink, static_cast<std::int32_t>(change->myConfig));
			aSink.Write(" ");
			if (values.myIsValid)
			{
				WriteNumber(aSink, static_cast<std::int32_t>(values.myValues[0]));
			}
			else
			{
				aSink.Write("?");
			}
			aSink.Write("\n");
			change = std::next(change);
		}
		return true;
	}
}
