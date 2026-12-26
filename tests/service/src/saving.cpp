// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "fakebackend.hpp"
#include "service/saving.hpp"

#include <initializer_list>

using Spindle::Answer;
using Spindle::Changes;
using Spindle::Order;
using Spindle::State;
using Spindle::Way;

namespace
{
	Changes MakeChanges(std::initializer_list<Spindle::Change> someChanges)
	{
		Changes changes{};
		for (const Spindle::Change &change : someChanges)
		{
			changes.myChanges[changes.myCount] = change;
			++changes.myCount;
		}
		return changes;
	}

	struct Bench
	{
		bool Save(std::initializer_list<Spindle::Change> someChanges)
		{
			myText.myText.clear();
			return Spindle::SaveParameters(MakeChanges(someChanges), myBackend, myText);
		}

		bool Finish(Way aWay)
		{
			myText.myText.clear();
			return Spindle::FinishChanges(aWay, myBackend, myText);
		}

		// The drive took Pr061, but not Pr075.
		void Fail()
		{
			myBackend.myChanges = MakeChanges({{61U, 200, 100}, {75U, 3000, 5000}});
			myBackend.myChanges.myIsPending = true;
			myBackend.myChanges.myMarker = 50;
			myBackend.myParameters[61] = 200;
			myBackend.mySnapshot.myView.myState = State::SyncFailed;
			myBackend.mySnapshot.myView.myDetail = 75U;
		}

		const Spindle::Change &GetSaved(std::size_t anIndex) const { return myBackend.myChanges.myChanges[anIndex]; }

		FakeBackend myBackend{};
		Text myText{};
	};
}

ZTEST_SUITE(saving, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(saving, test_parse)
{
	const std::optional<Changes> changes{Spindle::ParseChanges("75,3000\n66,-300\n")};
	zassert_true(changes.has_value());
	zassert_equal(changes->myCount, 2U);
	zassert_equal(changes->myChanges[1].myParameter, 66U);
	zassert_equal(changes->myChanges[1].myConfig, -300);
	zassert_true(Spindle::ParseChanges("75,3000").has_value(), "the last line may end without a line feed");
	for (const char *const text : {"", "\n", "75", "75,", ",3", "x,3", "75,x", "75,32768", "75,-32769", "65536,1", "-1,1", "75,1,2", "75, 1", "75,1\n\n66,2\n"})
	{
		zassert_false(Spindle::ParseChanges(text).has_value(), "'%s'", text);
	}
	std::string text{};
	for (int i{0}; i < 120; ++i)
	{
		text += "1,1\n";
	}
	zassert_true(Spindle::ParseChanges(text).has_value());
	zassert_false(Spindle::ParseChanges(text + "1,1\n").has_value(), "too many");
}

ZTEST(saving, test_only_what_is_different)
{
	Bench bench;
	zassert_true(bench.Save({{61U, 100, 0}, {75U, 3000, 0}, {60U, 7, 0}}), "%s", bench.myText.myText.c_str());
	zassert_equal(bench.myBackend.myOrders.at(0).first, Order::StartSetup, "before it looks what the drive has");
	zassert_equal(bench.myBackend.mySaveCount, 1);
	zassert_equal(bench.myBackend.myChanges.myCount, 2U);
	zassert_equal(bench.GetSaved(0).myParameter, 75U);
	zassert_equal(bench.GetSaved(0).myConfig, 3000);
	zassert_equal(bench.GetSaved(0).myBefore, 5000);
	zassert_equal(bench.GetSaved(1).myParameter, 60U);
	zassert_equal(bench.myBackend.myChanges.myMarker, 50);
	zassert_false(bench.myBackend.myChanges.myIsResumed);
	zassert_true(bench.myText.Has("Saving"), "%s", bench.myText.myText.c_str());
}

ZTEST(saving, test_nothing_to_change)
{
	Bench bench;
	zassert_true(bench.Save({{75U, 5000, 0}}));
	zassert_equal(bench.myBackend.mySaveCount, 0);
	zassert_true(bench.myText.Has("already"), "%s", bench.myText.myText.c_str());
	zassert_equal(bench.myBackend.myOrders.back().first, Order::StopSetup, "don't keep the motor locked");

	// But only if this is what locked it.
	bench.myBackend.mySnapshot.myView.myState = State::Setup;
	bench.myBackend.myOrders.clear();
	zassert_true(bench.Save({{75U, 5000, 0}}));
	zassert_equal(bench.myBackend.myOrders.back().first, Order::StartSetup);
	zassert_false(bench.Save({}));
}

ZTEST(saving, test_unsafe_values_are_refused)
{
	// The e-stop's input, the start of the motor, the speed, an unknown one, and one twice.
	for (const auto &changes : {MakeChanges({{75U, 3000, 0}, {100U, 1, 0}}), MakeChanges({{98U, 1, 0}}), MakeChanges({{137U, 0, 0}}), MakeChanges({{8U, 1, 0}}), MakeChanges({{75U, 1, 0}, {75U, 2, 0}})})
	{
		Bench bench;
		zassert_false(Spindle::SaveParameters(changes, bench.myBackend, bench.myText));
		zassert_true(bench.myText.Has("Pr"), "%s", bench.myText.myText.c_str());
		zassert_equal(bench.myBackend.mySaveCount, 0);
		zassert_true(bench.myBackend.myOrders.empty());
	}
}

ZTEST(saving, test_when_it_is_not_possible)
{
	Bench bench;
	bench.myBackend.myIsPossible = false;
	zassert_false(bench.Save({{75U, 3000, 0}}));
	zassert_true(bench.myText.Has("Off"), "%s", bench.myText.myText.c_str());
	bench.myBackend.mySnapshot.myView.myState = State::SyncFailed;
	zassert_false(bench.Save({{75U, 3000, 0}}));
	zassert_true(bench.myText.Has("last changes"), "%s", bench.myText.myText.c_str());

	Bench silent;
	silent.myBackend.myAnswer = Answer::NoReply;
	zassert_false(silent.Save({{75U, 3000, 0}}));
	zassert_true(silent.myText.Has("The drive doesn't answer\n"), "%s", silent.myText.myText.c_str());
	zassert_equal(silent.myBackend.myOrders.back().first, Order::StopSetup);

	Bench hidden;
	hidden.myBackend.myHidden = {75};
	zassert_false(hidden.Save({{75U, 3000, 0}}));
	zassert_true(hidden.myText.Has("Pr075"), "%s", hidden.myText.myText.c_str());
	zassert_equal(hidden.myBackend.mySaveCount, 0);

	Bench stuck;
	stuck.myBackend.myImpossible = {Order::StopSetup};
	zassert_true(stuck.Save({{75U, 5000, 0}}));
	zassert_true(stuck.myText.Has("Setup mode is still on"), "%s", stuck.myText.myText.c_str());

	Bench full;
	full.myBackend.myIsSaved = false;
	zassert_false(full.Save({{75U, 3000, 0}}));
	zassert_true(full.myText.Has("nothing was changed"), "%s", full.myText.myText.c_str());
	zassert_equal(full.myBackend.myOrders.back().first, Order::StopSetup);
}

ZTEST(saving, test_works_without_the_marker)
{
	Bench bench;
	bench.myBackend.myHidden = {153};
	zassert_true(bench.Save({{75U, 3000, 0}}));
	zassert_equal(bench.myBackend.mySaveCount, 1);
}

ZTEST(saving, test_show)
{
	Bench bench;
	zassert_true(Spindle::ShowChanges(bench.myBackend, bench.myText));
	zassert_true(bench.myText.Has("No changes are waiting\n"), "%s", bench.myText.myText.c_str());
	bench.myText.myText.clear();

	bench.Fail();
	bench.myBackend.myChanges.myChanges[2] = {60U, 7, 0};
	bench.myBackend.myChanges.myCount = 3U;
	bench.myBackend.myHidden = {60};
	zassert_true(Spindle::ShowChanges(bench.myBackend, bench.myText));
	zassert_str_equal(bench.myText.myText.c_str(), "Parameter Config Drive\nPr061 200 200\nPr075 3000 5000\nPr060 7 ?\n");
}

ZTEST(saving, test_retry)
{
	Bench bench;
	bench.Fail();
	zassert_true(bench.Finish(Way::Retry));
	zassert_equal(bench.myBackend.mySaveCount, 1);
	zassert_equal(bench.myBackend.myChanges.myCount, 2U);
	zassert_equal(bench.GetSaved(1).myConfig, 3000);
	zassert_equal(bench.myBackend.myChanges.myMarker, 50);
	zassert_true(bench.myBackend.myChanges.myIsResumed, "the drive may have some that it hasn't stored");
}

ZTEST(saving, test_undo)
{
	Bench bench;
	bench.Fail();
	zassert_true(bench.Finish(Way::Undo));
	zassert_equal(bench.GetSaved(0).myConfig, 100);
	zassert_equal(bench.GetSaved(1).myConfig, 5000);
	zassert_true(bench.myBackend.myChanges.myIsResumed);
}

ZTEST(saving, test_keep)
{
	Bench bench;
	bench.Fail();
	bench.myBackend.myChanges.myChanges[2] = {60U, 7, 0};
	bench.myBackend.myChanges.myCount = 3U;
	bench.myBackend.myHidden = {60};
	zassert_true(bench.Finish(Way::Keep));
	zassert_equal(bench.myBackend.myChanges.myCount, 2U, "without what can't be read");
	zassert_equal(bench.GetSaved(0).myConfig, 200);
	zassert_equal(bench.GetSaved(1).myConfig, 5000);
	zassert_true(bench.myBackend.myChanges.myIsResumed);
}

// Then there must be a way out too.
ZTEST(saving, test_keep_if_the_drive_cannot_store)
{
	Bench bench;
	bench.Fail();
	bench.myBackend.mySnapshot.myView.myDetail = 0U;
	zassert_true(bench.Finish(Way::Keep));
	zassert_equal(bench.myBackend.mySaveCount, 0);
	zassert_equal(bench.myBackend.myOrders.back().first, Order::ForgetChanges);
	zassert_true(bench.myText.Has("switched off"), "%s", bench.myText.myText.c_str());
}

ZTEST(saving, test_nothing_to_finish)
{
	Bench bench;
	for (const Way way : {Way::Retry, Way::Undo, Way::Keep})
	{
		zassert_false(bench.Finish(way));
		zassert_false(bench.myText.myText.empty());
	}
	bench.Fail();
	bench.myBackend.mySnapshot.myView.myState = State::Synchronizing;
	zassert_false(bench.Finish(Way::Undo), "the drive is still at it");
	bench.Fail();
	bench.myBackend.myAnswer = Answer::NoReply;
	zassert_false(bench.Finish(Way::Keep));
	zassert_equal(bench.myBackend.mySaveCount, 0);
}
