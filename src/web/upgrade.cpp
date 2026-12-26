// SPDX-License-Identifier: MIT

#include "web/upgrade.hpp"

#include <zephyr/kernel.h>

#if defined(CONFIG_MCUBOOT_IMG_MANAGER)
#include <zephyr/dfu/flash_img.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
#endif

namespace Spindle
{
#if defined(CONFIG_MCUBOOT_IMG_MANAGER)
	namespace
	{
		// Too large for a stack.
		flash_img_context writer{};
		constexpr std::uint8_t slot{PARTITION_ID(slot1_partition)};
	}

	bool Upgrade::Write(std::uint32_t aPosition, std::string_view someBytes)
	{
		if (aPosition == 0U)
		{
			myPosition = 0U;
			myIsOpen = (flash_img_init_id(&writer, slot) == 0);
		}
		// After an error, the whole firmware has to come again.
		myIsOpen = myIsOpen && (aPosition == myPosition) &&
				   (flash_img_buffered_write(&writer, reinterpret_cast<const std::uint8_t *>(someBytes.data()), someBytes.size(), false) == 0);
		myPosition += static_cast<std::uint32_t>(someBytes.size());
		return myIsOpen;
	}

	bool Upgrade::Finish()
	{
		mcuboot_img_header header{};
		const bool isWritten{myIsOpen && (flash_img_buffered_write(&writer, nullptr, 0U, true) == 0)};
		myIsOpen = false;
		return isWritten && (boot_read_bank_header(slot, &header, sizeof(header)) == 0) && (header.h.v1.image_size < myPosition) &&
			   (boot_request_upgrade(BOOT_UPGRADE_TEST) == 0);
	}

	void Upgrade::Confirm()
	{
		if (!boot_is_img_confirmed())
		{
			static_cast<void>(boot_write_img_confirmed());
		}
	}
#else
	bool Upgrade::Write(std::uint32_t, std::string_view) { return false; }
	bool Upgrade::Finish() { return false; }
	void Upgrade::Confirm() {}
#endif
}
