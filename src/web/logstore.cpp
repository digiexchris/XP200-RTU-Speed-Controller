// SPDX-License-Identifier: MIT

#include "web/logstore.hpp"

#include "machine/countdown.hpp"

#include <zephyr/kernel.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_output.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace Spindle
{
	namespace
	{
		constexpr std::uint32_t storeSize{8192U};
		constexpr std::size_t lineSize{128U};
		constexpr std::size_t partSize{256U};
		constexpr std::uint32_t maxPartCount{16U}; // per answer

		K_MUTEX_DEFINE(lock);
		std::array<char, storeSize> store{};
		std::uint32_t storeEnd{0U}; // the number of characters since power-up

		std::uint32_t GetStart() { return (storeEnd > storeSize) ? (storeEnd - storeSize) : 0U; }

		char GetCharacter(std::uint32_t aPosition) { return store[static_cast<std::size_t>(aPosition % storeSize)]; }

		// The oldest line has usually lost its start, so begin at the next one.
		std::uint32_t FindFirstLine()
		{
			std::uint32_t position{GetStart()};
			if (position > 0U)
			{
				while ((position < storeEnd) && (GetCharacter(position) != '\n'))
				{
					position = CountUp(position);
				}
				position = std::min(CountUp(position), storeEnd);
			}
			return position;
		}

		// Fills the part as far as possible. Returns the position after it.
		std::uint32_t CopyPart(std::uint32_t aPosition, std::array<char, partSize> &aPart)
		{
			std::uint32_t position{aPosition};
			for (char &character : aPart)
			{
				if (position < storeEnd)
				{
					character = GetCharacter(position);
					position = CountUp(position);
				}
			}
			return position;
		}

		int Append(std::uint8_t *someData, std::size_t aSize, void *) noexcept
		{
			static_cast<void>(k_mutex_lock(&lock, K_FOREVER));
			for (const char character : std::string_view{reinterpret_cast<const char *>(someData), aSize})
			{
				if (character != '\r')
				{
					store[static_cast<std::size_t>(storeEnd % storeSize)] = character;
					storeEnd = CountUp(storeEnd);
				}
			}
			static_cast<void>(k_mutex_unlock(&lock));
			return static_cast<int>(aSize);
		}

		std::array<std::uint8_t, lineSize> line{};
		LOG_OUTPUT_DEFINE(output, &Append, line.data(), line.size());

		void Process(const log_backend *const, log_msg_generic *aMessage) noexcept
		{
			constexpr std::uint32_t flags{LOG_OUTPUT_FLAG_LEVEL | LOG_OUTPUT_FLAG_TIMESTAMP | LOG_OUTPUT_FLAG_FORMAT_TIMESTAMP};
			log_output_msg_process(&output, &aMessage->log, flags);
		}

		// The program is about to stop, so nobody can read it any more.
		void Panic(const log_backend *const) noexcept {}

		const log_backend_api api{.process = &Process, .panic = &Panic};
		LOG_BACKEND_DEFINE(webLog, api, true);
	}

	std::uint32_t ReadLog(std::uint32_t aPosition, Sink &aSink)
	{
		std::uint32_t position{aPosition};
		std::array<char, partSize> part{};
		std::uint32_t partsLeft{maxPartCount};
		while (partsLeft > 0U)
		{
			static_cast<void>(k_mutex_lock(&lock, K_FOREVER));
			if ((position > storeEnd) || (position < GetStart()) || (position == 0U))
			{
				position = FindFirstLine();
			}
			const std::uint32_t end{CopyPart(position, part)};
			static_cast<void>(k_mutex_unlock(&lock));

			// The sink may be slow, and the log must not wait for it.
			const std::size_t size{static_cast<std::size_t>(CountDown(end, position))};
			aSink.Write(std::string_view{part.data(), size});
			position = end;
			partsLeft = (size == part.size()) ? CountDown(partsLeft, 1U) : 0U;
		}
		return position;
	}
}
