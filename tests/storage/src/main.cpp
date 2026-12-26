// SPDX-License-Identifier: MIT

// The record of the drive's new parameters, in simulated flash.

#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include "service/flashstore.hpp"

#include <array>

using Spindle::Change;
using Spindle::Changes;
using Spindle::FlashStore;

namespace
{
	constexpr const char *key{"panel/changes"};

	// The simulated flash is a file, which an earlier run may have left.
	void *EraseStore()
	{
		const flash_area *area{nullptr};
		zassert_ok(flash_area_open(PARTITION_ID(storage_partition), &area));
		zassert_ok(flash_area_flatten(area, 0, area->fa_size));
		flash_area_close(area);
		return nullptr;
	}

	void CheckSame(const Changes &someChanges, const Changes &someOthers)
	{
		zassert_equal(someChanges.myCount, someOthers.myCount);
		zassert_equal(someChanges.myMarker, someOthers.myMarker);
		zassert_equal(someChanges.myIsPending, someOthers.myIsPending);
		zassert_equal(someChanges.myIsResumed, someOthers.myIsResumed);
		zassert_equal(someChanges.myIsRestartNeeded, someOthers.myIsRestartNeeded);
		for (std::size_t i{0U}; i < someChanges.myCount; ++i)
		{
			const Change &change{someChanges.myChanges[i]};
			const Change &other{someOthers.myChanges[i]};
			zassert_equal(change.myParameter, other.myParameter, "%zu", i);
			zassert_equal(change.myConfig, other.myConfig, "%zu", i);
			zassert_equal(change.myBefore, other.myBefore, "%zu", i);
		}
	}

	Changes MakeChanges()
	{
		Changes changes{};
		changes.myChanges[0] = {75U, 3000, 5000};
		changes.myChanges[1] = {66U, -300, 32767};
		changes.myCount = 2U;
		changes.myMarker = -50;
		changes.myIsPending = true;
		return changes;
	}
}

ZTEST_SUITE(storage, nullptr, EraseStore, nullptr, nullptr, nullptr);

ZTEST(storage, test_1_empty)
{
	FlashStore store{};
	CheckSame(store.Load(), Changes{});
}

ZTEST(storage, test_2_there_and_back)
{
	FlashStore store{};
	Changes changes{MakeChanges()};
	zassert_true(store.Save(changes));
	CheckSame(FlashStore{}.Load(), changes);

	changes.myIsPending = false;
	changes.myIsRestartNeeded = true;
	zassert_true(store.Save(changes));
	CheckSame(FlashStore{}.Load(), changes);
	changes.myIsResumed = true;
	zassert_true(store.Save(changes));
	CheckSame(FlashStore{}.Load(), changes);

	zassert_true(store.Save(Changes{}));
	CheckSame(FlashStore{}.Load(), Changes{});
}

ZTEST(storage, test_3_as_many_as_possible)
{
	FlashStore store{};
	Changes changes{MakeChanges()};
	for (std::size_t i{0U}; i < Changes::maxCount; ++i)
	{
		changes.myChanges[i] = {75U, static_cast<std::int16_t>(i * 200U), static_cast<std::int16_t>(-static_cast<int>(i))};
	}
	changes.myCount = Changes::maxCount;
	// More often than fits, so that the flash has to be tidied up.
	for (int i{0}; i < 40; ++i)
	{
		changes.myMarker = static_cast<std::int16_t>(i);
		zassert_true(store.Save(changes), "%d", i);
	}
	CheckSame(FlashStore{}.Load(), changes);
}

// From another version of the firmware, for instance.
ZTEST(storage, test_4_nonsense_is_ignored)
{
	FlashStore store{};
	zassert_true(store.Save(MakeChanges()));
	std::array<std::uint8_t, 800U> record{};
	const ssize_t size{settings_load_one(key, record.data(), record.size())};
	zassert_true(size > 12);

	const auto isIgnored{[&record](std::size_t aSize)
						 {
							 zassert_ok(settings_save_one(key, record.data(), aSize));
							 return !FlashStore{}.Load().myIsPending;
						 }};
	const std::size_t length{static_cast<std::size_t>(size)};
	zassert_false(isIgnored(length));
	zassert_true(isIgnored(length - 1U));
	zassert_true(isIgnored(length + 1U));
	zassert_true(isIgnored(1U));
	zassert_true(isIgnored(record.size()));
	++record[0];
	zassert_true(isIgnored(length), "another format");
	--record[0];
	zassert_false(isIgnored(length));

	// The panel itself starts and stops the motor. Nothing else may do it.
	for (const std::uint16_t parameter : {98U, 137U, 8U})
	{
		Changes changes{MakeChanges()};
		changes.myChanges[1].myParameter = parameter;
		zassert_true(store.Save(changes));
		zassert_false(FlashStore{}.Load().myIsPending, "Pr%u", parameter);
	}
}
