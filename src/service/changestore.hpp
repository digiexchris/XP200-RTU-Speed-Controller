// SPDX-License-Identifier: MIT

#ifndef SERVICE_CHANGESTORE_HPP
#define SERVICE_CHANGESTORE_HPP

// Where the panel keeps the drive's new parameters until the drive has them. No Zephyr and
// no hardware.

#include "control/changes.hpp"

namespace Spindle
{
	class ChangeStore
	{
	public:
		ChangeStore() = default;
		ChangeStore(const ChangeStore &) = delete;
		ChangeStore(ChangeStore &&) = delete;
		ChangeStore &operator=(const ChangeStore &) = delete;
		ChangeStore &operator=(ChangeStore &&) = delete;

		// Nothing is pending if there is nothing stored.
		[[nodiscard]] virtual Changes Load() = 0;
		// Only called while the motor is off, as this may stop the whole program for a moment.
		[[nodiscard]] virtual bool Save(const Changes &someChanges) = 0;

	protected:
		~ChangeStore() = default; // never deleted through this class
	};

	// For a panel without a place to keep them. If it loses its power halfway, the drive has
	// some of the new parameters, but hasn't stored them.
	class NoChangeStore final : public ChangeStore
	{
	public:
		[[nodiscard]] Changes Load() override
		{
			const Changes none;
			return none;
		}
		[[nodiscard]] bool Save(const Changes &) override { return true; }
	};
}

#endif
