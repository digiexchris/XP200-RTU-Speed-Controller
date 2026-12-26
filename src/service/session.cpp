// SPDX-License-Identifier: MIT

#include "service/session.hpp"

#include <algorithm>

namespace Spindle
{
	bool Sessions::MayTry(std::uint32_t aNowMs) const
	{
		return (myWrongCount < maxTryCount) || ((aNowMs - myLastWrongAtMs) >= lockTimeMs);
	}

	void Sessions::NoteWrongPassword(std::uint32_t aNowMs)
	{
		const std::uint32_t count{myWrongCount};
		myWrongCount = (count < maxTryCount) ? (count + 1U) : maxTryCount;
		myLastWrongAtMs = aNowMs;
	}

	void Sessions::Start(std::uint64_t aKey)
	{
		myKeys[myNext] = aKey;
		const std::size_t last{myNext};
		myNext = (last < (maxCount - 1U)) ? (last + 1U) : 0U;
		myWrongCount = 0U;
	}

	bool Sessions::IsKey(std::uint64_t aKey) const
	{
		return (aKey != 0U) && std::any_of(myKeys.begin(), myKeys.end(), [aKey](std::uint64_t anOther)
										   { return anOther == aKey; });
	}

	void Sessions::End(std::uint64_t aKey)
	{
		constexpr std::uint64_t nobody{0U};
		std::replace(myKeys.begin(), myKeys.end(), aKey, nobody);
	}

	void Sessions::EndAll() { myKeys.fill(0U); }
}
