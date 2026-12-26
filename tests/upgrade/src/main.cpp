// SPDX-License-Identifier: MIT

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include "web/upgrade.hpp"

#include <algorithm>
#include <string>
#include <vector>

using Spindle::Upgrade;

namespace
{
	constexpr std::size_t headerSize{32U};

	// The start of MCUboot's header: magic, load address, header size, sizes.
	std::string MakeFirmware(std::uint32_t anImageSize)
	{
		std::string firmware(headerSize + anImageSize, '\x5A');
		const std::vector<std::uint32_t> header{0x96F3B83DU, 0U, headerSize, anImageSize, 0U, 0x00000201U, 0U, 0U};
		std::copy_n(reinterpret_cast<const char *>(header.data()), headerSize, firmware.begin());
		return firmware;
	}

	bool Send(Upgrade &anUpgrade, const std::string &aFirmware, std::size_t aPartSize = 4096U)
	{
		bool isDone{true};
		for (std::size_t position{0U}; isDone && (position < aFirmware.size()); position += aPartSize)
		{
			isDone = anUpgrade.Write(static_cast<std::uint32_t>(position), std::string_view{aFirmware}.substr(position, aPartSize));
		}
		return isDone;
	}

	std::string ReadSlot(std::size_t aSize)
	{
		const flash_area *area{nullptr};
		zassert_ok(flash_area_open(PARTITION_ID(slot1_partition), &area));
		std::string content(aSize, '\0');
		zassert_ok(flash_area_read(area, 0, content.data(), content.size()));
		flash_area_close(area);
		return content;
	}

	void Before(void *) { zassert_ok(boot_erase_img_bank(PARTITION_ID(slot1_partition))); }
}

ZTEST_SUITE(upgrade, nullptr, nullptr, Before, nullptr, nullptr);

ZTEST(upgrade, test_new_firmware_is_tried_once)
{
	Upgrade upgrade{};
	const std::string firmware{MakeFirmware(20001U)};
	zassert_true(Send(upgrade, firmware));
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_NONE, "not before the end");
	zassert_true(upgrade.Finish());
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_TEST);
	zassert_true(ReadSlot(firmware.size()) == firmware);
}

ZTEST(upgrade, test_starting_again)
{
	Upgrade upgrade{};
	zassert_true(Send(upgrade, MakeFirmware(9000U)));
	const std::string firmware{MakeFirmware(12000U)};
	zassert_true(Send(upgrade, firmware));
	zassert_true(upgrade.Finish());
	zassert_true(ReadSlot(firmware.size()) == firmware);
	zassert_true(Send(upgrade, firmware), "also after the end");
	zassert_true(upgrade.Finish());
}

ZTEST(upgrade, test_parts_must_be_in_order)
{
	Upgrade upgrade{};
	const std::string firmware{MakeFirmware(9000U)};
	zassert_false(upgrade.Write(4096U, "x"), "no start");
	zassert_true(upgrade.Write(0U, std::string_view{firmware}.substr(0U, 4096U)));
	zassert_false(upgrade.Write(8192U, "x"));
	zassert_false(upgrade.Write(4096U, "x"), "start again after an error");
	zassert_false(upgrade.Finish());
}

ZTEST(upgrade, test_incomplete_or_other_files)
{
	Upgrade upgrade{};
	zassert_false(upgrade.Finish());

	std::string firmware{MakeFirmware(9000U)};
	firmware.resize(8000U);
	zassert_true(Send(upgrade, firmware));
	zassert_false(upgrade.Finish(), "the end is missing");

	zassert_true(Send(upgrade, std::string(9000U, 'x')));
	zassert_false(upgrade.Finish(), "not a firmware");
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_NONE);
}

ZTEST(upgrade, test_too_large)
{
	Upgrade upgrade{};
	zassert_false(Send(upgrade, MakeFirmware(PARTITION_SIZE(slot1_partition))));
	zassert_false(upgrade.Finish());
}
