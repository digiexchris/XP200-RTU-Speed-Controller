// SPDX-License-Identifier: MIT

#ifndef SERVICE_SINK_HPP
#define SERVICE_SINK_HPP

#include <cstdint>
#include <string_view>

namespace Spindle
{
	// Where text goes: the console, a web page or a file.
	class Sink
	{
	public:
		Sink() = default;
		Sink(const Sink &) = delete;
		Sink(Sink &&) = delete;
		Sink &operator=(const Sink &) = delete;
		Sink &operator=(Sink &&) = delete;

		virtual void Write(std::string_view aText) = 0;

	protected:
		~Sink() = default; // never deleted through this class
	};

	void WriteNumber(Sink &aSink, std::int32_t aNumber);
	void WriteHex(Sink &aSink, std::uint8_t aByte); // two digits
}

#endif
