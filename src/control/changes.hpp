// SPDX-License-Identifier: MIT

#ifndef CONTROL_CHANGES_HPP
#define CONTROL_CHANGES_HPP

#include <array>
#include <cstddef>
#include <cstdint>

namespace Spindle
{
	struct Change
	{
		std::uint16_t myParameter{0U};
		std::int16_t myConfig{0}; // what someone chose
		std::int16_t myBefore{0}; // what the drive had
	};

	// New values for the drive's parameters. The panel keeps them in its flash until the
	// drive has them, so that a power failure can't leave the drive with half of them.
	struct Changes
	{
		static constexpr std::size_t maxCount{120U}; // more than the drive has

		// The stored value of the parameter that shows whether the drive has restarted.
		std::int16_t myMarker{0};
		std::array<Change, maxCount> myChanges;
		std::uint8_t myCount{0U};
		bool myIsPending{false};	   // the drive doesn't have them yet
		bool myIsResumed{false};	   // it may have some, but not stored
		bool myIsRestartNeeded{false}; // it has them, but some only work after a restart
	};
}

#endif
