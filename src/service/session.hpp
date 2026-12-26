// SPDX-License-Identifier: MIT

#ifndef SERVICE_SESSION_HPP
#define SERVICE_SESSION_HPP

// Who is logged in to the web page. Whether a password is right is decided elsewhere. No
// Zephyr and no hardware.

#include <array>
#include <cstddef>
#include <cstdint>

namespace Spindle
{
	// A page gets a random key when it logs in, and sends it with everything it asks for.
	class Sessions
	{
	public:
		static constexpr std::size_t maxCount{4U}; // then the oldest one is logged out
		static constexpr std::uint32_t maxTryCount{5U};
		static constexpr std::uint32_t lockTimeMs{30000U};

		// After too many wrong passwords, nobody can log in for a while.
		[[nodiscard]] bool MayTry(std::uint32_t aNowMs) const;
		void NoteWrongPassword(std::uint32_t aNowMs);

		void Start(std::uint64_t aKey);
		[[nodiscard]] bool IsKey(std::uint64_t aKey) const;
		void End(std::uint64_t aKey);
		void EndAll();

	private:
		std::array<std::uint64_t, maxCount> myKeys{}; // 0: nobody
		std::size_t myNext{0U};
		std::uint32_t myWrongCount{0U};
		std::uint32_t myLastWrongAtMs{0U};
	};
}

#endif
