// SPDX-License-Identifier: MIT

#include "service/flashstore.hpp"

#include "control/settings.hpp"

#include <zephyr/settings/settings.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace Spindle
{
	namespace
	{
		constexpr const char *key{"panel/changes"};
		constexpr std::uint8_t format{1U}; // change this if the record changes
		constexpr std::uint32_t pendingBit{1U};
		constexpr std::uint32_t resumedBit{2U};
		constexpr std::uint32_t restartBit{4U};
		constexpr std::uint32_t byteBase{256U};

		// The format, the bits, the marker (2 bytes) and the count.
		constexpr std::size_t headerSize{5U};
		constexpr std::size_t changeSize{6U};
		constexpr std::size_t maxSize{headerSize + (changeSize * Changes::maxCount)};
		// One more than needed, to notice a record that is too long.
		using Record = std::array<std::uint8_t, maxSize + 1U>;

		constexpr std::size_t GetSize(std::uint8_t aCount) { return headerSize + (changeSize * static_cast<std::size_t>(aCount)); }

		class Writer
		{
		public:
			explicit Writer(Record &aRecord) noexcept
				: myNext{aRecord.begin()}
			{
			}
			void PutByte(std::uint8_t aByte)
			{
				*myNext = aByte;
				myNext = std::next(myNext);
			}
			void PutWord(std::uint16_t aWord)
			{
				PutByte(static_cast<std::uint8_t>(static_cast<std::uint32_t>(aWord) / byteBase));
				PutByte(static_cast<std::uint8_t>(static_cast<std::uint32_t>(aWord) % byteBase));
			}
			void PutNumber(std::int16_t aNumber) { PutWord(static_cast<std::uint16_t>(aNumber)); }
			[[nodiscard]] Record::const_iterator GetEnd() const { return myNext; }

		private:
			Record::iterator myNext;
		};

		class Reader
		{
		public:
			explicit Reader(const Record &aRecord) noexcept
				: myNext{aRecord.begin()}
			{
			}
			std::uint8_t TakeByte()
			{
				const std::uint8_t byte{*myNext};
				myNext = std::next(myNext);
				return byte;
			}
			std::uint16_t TakeWord()
			{
				const std::uint32_t high{static_cast<std::uint32_t>(TakeByte())};
				const std::uint32_t low{static_cast<std::uint32_t>(TakeByte())};
				return static_cast<std::uint16_t>((high * byteBase) + low);
			}
			std::int16_t TakeNumber() { return static_cast<std::int16_t>(TakeWord()); }

		private:
			Record::const_iterator myNext;
		};

		// Returns the size, or 0 if there is no record.
		std::size_t Read(Record &aRecord)
		{
			// Starting the settings does nothing if it has already been done.
			if (settings_subsys_init() != 0)
			{
				return 0U;
			}
			const ssize_t size{settings_load_one(key, aRecord.data(), aRecord.size())};
			return (size > 0) ? static_cast<std::size_t>(size) : static_cast<std::size_t>(0U);
		}
	}

	Changes FlashStore::Load()
	{
		Record record{};
		const std::size_t size{Read(record)};
		Reader reader{record};
		const bool isKnown{static_cast<std::uint32_t>(reader.TakeByte()) == static_cast<std::uint32_t>(format)};
		const std::uint32_t bits{static_cast<std::uint32_t>(reader.TakeByte())};

		Changes changes;
		changes.myMarker = reader.TakeNumber();
		changes.myCount = reader.TakeByte();
		const std::uint32_t count{static_cast<std::uint32_t>(changes.myCount)};
		bool isValid{isKnown && (count <= static_cast<std::uint32_t>(Changes::maxCount)) && (size == GetSize(changes.myCount))};
		std::uint32_t i{0U};
		while (isValid && (i < count))
		{
			Change &change{changes.myChanges[static_cast<std::size_t>(i)]};
			change.myParameter = reader.TakeWord();
			change.myConfig = reader.TakeNumber();
			change.myBefore = reader.TakeNumber();
			// Its values were checked before they were stored.
			isValid = IsWritable(change.myParameter) && !IsControlled(change.myParameter);
			++i;
		}
		changes.myIsPending = (bits & pendingBit) != 0U;
		changes.myIsResumed = (bits & resumedBit) != 0U;
		changes.myIsRestartNeeded = (bits & restartBit) != 0U;
		const Changes none;
		return isValid ? changes : none;
	}

	bool FlashStore::Save(const Changes &someChanges)
	{
		const std::uint32_t count{static_cast<std::uint32_t>(someChanges.myCount)};
		if (count > static_cast<std::uint32_t>(Changes::maxCount))
		{
			return false;
		}
		Record record{};
		Writer writer{record};
		writer.PutByte(format);
		writer.PutByte(static_cast<std::uint8_t>((someChanges.myIsPending ? pendingBit : 0U) | (someChanges.myIsResumed ? resumedBit : 0U) |
												 (someChanges.myIsRestartNeeded ? restartBit : 0U)));
		writer.PutNumber(someChanges.myMarker);
		writer.PutByte(someChanges.myCount);
		for (std::uint32_t i{0U}; i < count; ++i)
		{
			const Change &change{someChanges.myChanges[static_cast<std::size_t>(i)]};
			writer.PutWord(change.myParameter);
			writer.PutNumber(change.myConfig);
			writer.PutNumber(change.myBefore);
		}

		// Doesn't wear the flash if nothing changes.
		Record stored{};
		const std::size_t storedSize{Read(stored)};
		const std::size_t size{GetSize(someChanges.myCount)};
		const Record::const_iterator start{record.begin()};
		const bool isSame{(storedSize == size) && std::equal(start, writer.GetEnd(), stored.begin())};
		return isSame || (settings_save_one(key, record.data(), size) == 0);
	}
}
