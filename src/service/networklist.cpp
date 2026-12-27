// SPDX-License-Identifier: MIT

#include "service/networklist.hpp"

#include <algorithm>
#include <iterator>
#include <string>

namespace Spindle
{
	namespace
	{
		// Each name has to fit on a line of its own.
		bool IsShowable(std::string_view aName)
		{
			using Traits = std::char_traits<char>; // compares characters as unsigned ones
			return !aName.empty() && (aName.size() <= NetworkStatus::maxNameLength) &&
				   std::none_of(aName.begin(), aName.end(), [](char aCharacter)
								{ return Traits::lt(aCharacter, ' ') || Traits::eq(aCharacter, '\x7F'); });
		}
	}

	void NetworkList::Add(std::string_view aName, std::int8_t aSignal, bool anIsOpen)
	{
		const auto end{std::next(myItems.begin(), static_cast<std::ptrdiff_t>(myCount))};
		const auto same{std::find_if(myItems.begin(), end, [aName](const Item &anItem)
									 { return std::string_view{anItem.myName.data()} == aName; })};
		const auto place{std::find_if(myItems.begin(), end, [aSignal](const Item &anItem)
									  { return anItem.mySignal < aSignal; })};
		const bool isKnown{same != end};
		const bool isFull{end == myItems.end()};
		// One that is known must have become stronger, and a full list needs a weaker one.
		if (!IsShowable(aName) || ((place == end) && (isKnown || isFull)) || (isKnown && (same->mySignal >= aSignal)))
		{
			return;
		}

		// It takes the place of itself, of the weakest one, or a free one, and then moves up.
		auto slot{same};
		if (!isKnown && isFull)
		{
			slot = std::prev(end);
		}
		const auto next{std::next(slot)};
		if (!isKnown && !isFull)
		{
			myCount = static_cast<std::size_t>(std::distance(myItems.begin(), next));
		}
		Item item{};
		static_cast<void>(std::copy(aName.begin(), aName.end(), item.myName.begin()));
		item.mySignal = aSignal;
		item.myIsOpen = anIsOpen;
		*slot = item;
		static_cast<void>(std::rotate(place, slot, next));
	}

	void NetworkList::Write(Sink &aSink) const
	{
		static_cast<void>(std::for_each(myItems.begin(), std::next(myItems.begin(), static_cast<std::ptrdiff_t>(myCount)), [&aSink](const Item &anItem)
										{
			WriteNumber(aSink, static_cast<std::int32_t>(anItem.mySignal));
			aSink.Write(anItem.myIsOpen ? ",open," : ",secured,");
			aSink.Write(std::string_view{anItem.myName.data()});
			aSink.Write("\n"); }));
	}
}
