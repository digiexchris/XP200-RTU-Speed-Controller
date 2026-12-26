// SPDX-License-Identifier: MIT

#ifndef SERVICE_FLASHSTORE_HPP
#define SERVICE_FLASHSTORE_HPP

#include "service/changestore.hpp"

namespace Spindle
{
	// Keeps the drive's new parameters in the panel's own flash. Only use it from one thread.
	class FlashStore final : public ChangeStore
	{
	public:
		[[nodiscard]] Changes Load() override;
		[[nodiscard]] bool Save(const Changes &someChanges) override;
	};
}

#endif
