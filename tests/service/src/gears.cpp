// SPDX-License-Identifier: MIT

#include <zephyr/ztest.h>

#include "service/gears.hpp"

#include <initializer_list>
#include <string>

using Spindle::GearButtons;
using Spindle::Gears;
using Spindle::ParseGears;
using Spindle::ToSpindleSpeed;
using Spindle::View;

namespace
{
	class Text final : public Spindle::Sink
	{
	public:
		void Write(std::string_view aText) override { myText += aText; }
		std::string myText{};
	};

	// A lathe: 3:5 from the motor to the gearbox, and four gears.
	constexpr const char *lathe{"3,5,1\nLow,1,8\nMid low,1,4\nMid high,1,2\nHigh,1,1\n"};

	Gears MakeLathe()
	{
		const std::optional<Gears> gears{ParseGears(lathe)};
		zassert_true(gears.has_value());
		return gears.value_or(Gears{});
	}
}

ZTEST_SUITE(gears, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(gears, test_without_gears_nothing_changes)
{
	const Gears gears{};
	zassert_true(Spindle::IsValid(gears));
	zassert_equal(ToSpindleSpeed(gears, 1250), 1250);
	zassert_equal(ToSpindleSpeed(gears, -3500), -3500);
}

ZTEST(gears, test_speeds)
{
	Gears gears{MakeLathe()};
	zassert_equal(ToSpindleSpeed(gears, 2000), 300); // 2000 * 3/5 * 1/4
	zassert_equal(ToSpindleSpeed(gears, -2000), -300);
	gears.mySelected = 3U;
	zassert_equal(ToSpindleSpeed(gears, 2000), 1200);
}

ZTEST(gears, test_rounding_is_to_the_nearest)
{
	Gears gears{};
	gears.myReduction = {1U, 3U};
	zassert_equal(ToSpindleSpeed(gears, 100), 33);
	zassert_equal(ToSpindleSpeed(gears, 200), 67);
	zassert_equal(ToSpindleSpeed(gears, -200), -67);
}

ZTEST(gears, test_extreme_ratios_fit)
{
	Gears gears{};
	gears.myReduction = {1000U, 1U};
	gears.myGears[0].myRatio = {1000U, 1U};
	gears.myCount = 1U;
	zassert_equal(ToSpindleSpeed(gears, 32767), 999999, "limited to what fits on the display");
	zassert_equal(ToSpindleSpeed(gears, -32768), -999999);
}

ZTEST(gears, test_view)
{
	View view{};
	view.mySpeed = -2000;
	view.mySelectedSpeed = 1000;
	Spindle::ApplyGears(MakeLathe(), view);
	zassert_equal(view.mySpeed, -300);
	zassert_equal(view.mySelectedSpeed, 150);
}

ZTEST(gears, test_text_there_and_back)
{
	const Gears gears{MakeLathe()};
	zassert_equal(gears.myCount, 4U);
	zassert_equal(gears.mySelected, 1U);
	zassert_str_equal(gears.myGears[2].myName.data(), "Mid high");
	Text text{};
	Spindle::WriteGears(gears, text);
	zassert_str_equal(text.myText.c_str(), lathe);

	const std::optional<Gears> none{ParseGears("1,1,0\n")};
	zassert_true(none.has_value());
	zassert_equal(none->myCount, 0U);
}

ZTEST(gears, test_bad_text)
{
	for (const char *text : {"", "3,5\n", "0,5,0\n", "3,0,0\n", "1001,1,0\n", "3,5,0,1\n", "3,5,1\nLow,1,8\n", "3,5,0\nLow,1\n", "3,5,0\n,1,2\n",
							 "3,5,0\nTooLongName,1,2\n", "3,5,0\nLow,1,-2\n", "3,5,0\nL\tw,1,2\n", "3,5,0\nL\xC3\xB6w,1,2\n", "3,5,0\nLow,1,2x\n",
							 "1,1,0\na,1,1\nb,1,1\nc,1,1\nd,1,1\ne,1,1\nf,1,1\ng,1,1\nh,1,1\ni,1,1\n"})
	{
		zassert_false(ParseGears(text).has_value(), "%s", text);
	}
}

ZTEST(gears, test_stored_gears_are_checked)
{
	Gears gears{MakeLathe()};
	gears.mySelected = 4U;
	zassert_false(Spindle::IsValid(gears));
	gears = MakeLathe();
	gears.myCount = 9U;
	zassert_false(Spindle::IsValid(gears));
	gears = MakeLathe();
	gears.myGears[3].myRatio.myInputTurns = 0U;
	zassert_false(Spindle::IsValid(gears));
	gears = MakeLathe();
	gears.myGears[0].myName.fill('x');
	zassert_false(Spindle::IsValid(gears));
}

ZTEST(gears, test_buttons)
{
	Gears gears{MakeLathe()};
	GearButtons buttons{};
	zassert_false(buttons.Update(true, false, gears), "pressed at power-up");
	zassert_false(buttons.Update(false, false, gears));
	zassert_true(buttons.Update(true, false, gears));
	zassert_equal(gears.mySelected, 2U);
	zassert_false(buttons.Update(true, false, gears), "still the same press");
	zassert_false(buttons.Update(false, false, gears));
	zassert_true(buttons.Update(true, false, gears));
	zassert_false(buttons.Update(false, false, gears));
	zassert_true(buttons.Update(true, false, gears));
	zassert_equal(gears.mySelected, 0U, "after the last comes the first");
	zassert_true(buttons.Update(false, true, gears));
	zassert_equal(gears.mySelected, 3U);

	Gears none{};
	zassert_false(buttons.Update(false, false, none));
	zassert_false(buttons.Update(true, false, none));
	zassert_equal(none.mySelected, 0U);
}

ZTEST(gears, test_equal_only_if_everything_is)
{
	const Gears gears{MakeLathe()};
	zassert_true(gears == gears);
	for (const char *const text : {"3,4,1\nLow,1,8\nMid low,1,4\nMid high,1,2\nHigh,1,1\n", "2,5,1\nLow,1,8\nMid low,1,4\nMid high,1,2\nHigh,1,1\n",
								   "3,5,2\nLow,1,8\nMid low,1,4\nMid high,1,2\nHigh,1,1\n", "3,5,1\nLow,1,8\nMid low,1,4\nMid high,1,2\n",
								   "3,5,1\nLow,1,8\nMid low,1,4\nMid high,1,2\nTop,1,1\n", "3,5,1\nLow,1,8\nMid low,1,4\nMid high,1,2\nHigh,2,1\n",
								   "3,5,1\nLow,1,8\nMid low,1,4\nMid high,1,2\nHigh,1,2\n"})
	{
		const std::optional<Gears> other{ParseGears(text)};
		zassert_true(other.has_value());
		zassert_false(gears == *other, "%s", text);
	}
}
