// SPDX-License-Identifier: MIT

#include "display/displaytask.hpp"

#include <zephyr/display/cfb.h>
#include <zephyr/drivers/display.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(display, LOG_LEVEL_INF);

namespace Spindle
{
	namespace
	{
		constexpr std::int32_t priority{10}; // below the control thread and Modbus
		constexpr std::int32_t drawIntervalMs{100};
		constexpr std::int32_t retryTimeMs{1000};

		// Zephyr's own fonts, in the order it lists them.
		constexpr std::uint8_t smallFont{0U}; // 10x16
		constexpr std::uint8_t largeFont{1U}; // 15x24

		constexpr std::int16_t firstColumn{0};
		constexpr std::int16_t titleRow{0};
		constexpr std::int16_t valueRow{24};
		constexpr std::int16_t footerRow{48};
	}

	DisplayTask::DisplayTask(const device *aDisplay) noexcept
		: myDisplay{aDisplay}
	{
	}

	void DisplayTask::Start()
	{
		k_msgq_init(&myQueue, reinterpret_cast<char *>(&myQueueBuffer), sizeof(View), 1U);
		static_cast<void>(k_thread_create(&myThread, myStack, K_KERNEL_STACK_SIZEOF(myStack), &Run, this, nullptr, nullptr,
										  static_cast<int>(priority), 0U, K_NO_WAIT));
		static_cast<void>(k_thread_name_set(&myThread, "display"));
	}

	void DisplayTask::Publish(const View &aView)
	{
		if (myIsPublished && (aView == myPublished))
		{
			return;
		}
		myIsPublished = (k_msgq_put(&myQueue, &aView, K_NO_WAIT) == 0);
		if (!myIsPublished)
		{
			// Full, so replace the old view. Don't empty the queue if it isn't full: that
			// would also wake the drawing thread, without a view.
			k_msgq_purge(&myQueue);
			myIsPublished = (k_msgq_put(&myQueue, &aView, K_NO_WAIT) == 0);
		}
		myPublished = aView;
	}

	void DisplayTask::Run(void *aTask, void *, void *) noexcept
	{
		static_cast<DisplayTask *>(aTask)->Draw();
	}

	void DisplayTask::Draw()
	{
		View view;
		static_cast<void>(k_msgq_get(&myQueue, &view, K_FOREVER));
		while (true)
		{
			const bool isShown{Prepare() ? Show(Compose(view)) : false};
			Report(isShown);
			static_cast<void>(k_msleep(drawIntervalMs));

			// Waits for the next view, or tries the same one again.
			static_cast<void>(k_msgq_get(&myQueue, &view, isShown ? K_FOREVER : K_MSEC(retryTimeMs)));
		}
	}

	// Once, not at every try. A display that has worked since is reported again.
	void DisplayTask::Report(bool anIsShown)
	{
		if (!anIsShown && !myIsFailureReported)
		{
			LOG_WRN("The display doesn't respond. Everything else works without it");
		}
		myIsFailureReported = !anIsShown;
	}

	// The display starts here rather than at boot, so that it can't delay the start of
	// the control thread, and may be connected later.
	bool DisplayTask::Prepare()
	{
		if (!device_is_ready(myDisplay) && (device_init(myDisplay) != 0))
		{
			return false;
		}
		if (!myIsPrepared)
		{
			myIsPrepared = (cfb_framebuffer_init(myDisplay) == 0);
		}
		return myIsPrepared;
	}

	bool DisplayTask::Show(const Screen &aScreen)
	{
		return (cfb_framebuffer_clear(myDisplay, false) == 0) &&
			   (cfb_framebuffer_set_font(myDisplay, largeFont) == 0) &&
			   (cfb_print(myDisplay, aScreen.myTitle.data(), firstColumn, titleRow) == 0) &&
			   (cfb_print(myDisplay, aScreen.myValue.data(), firstColumn, valueRow) == 0) &&
			   (cfb_framebuffer_set_font(myDisplay, smallFont) == 0) &&
			   (cfb_print(myDisplay, aScreen.myFooter.data(), firstColumn, footerRow) == 0) &&
			   (cfb_framebuffer_finalize(myDisplay) == 0) &&
			   (display_blanking_off(myDisplay) == 0);
	}
}
