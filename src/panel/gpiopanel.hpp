// SPDX-License-Identifier: MIT

#ifndef PANEL_GPIOPANEL_HPP
#define PANEL_GPIOPANEL_HPP

// Reads the panel's pins and encoder, which the devicetree's zephyr,user node lists.

#include "panel/panel.hpp"

#include <cstdint>

namespace Spindle
{
	class GpioPanel
	{
	public:
		// Returns false if any part can't be used. Then the e-stop reads as pressed.
		[[nodiscard]] bool Init();

		// If any pin can't be read, the e-stop reads as pressed.
		[[nodiscard]] Pins Read();

		[[nodiscard]] static std::uint8_t GetCountsPerStep() noexcept;

	private:
		std::int32_t myEncoderCount{0};
		bool myIsReady{false};
	};
}

#endif
