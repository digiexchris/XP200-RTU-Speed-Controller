// SPDX-License-Identifier: MIT

#ifndef DISPLAY_DISPLAYTASK_HPP
#define DISPLAY_DISPLAYTASK_HPP

// Draws on the display from a thread of its own, with a low priority, so that a
// missing or stuck display can't hold up the control thread.

#include "display/screen.hpp"

#include <zephyr/device.h>
#include <zephyr/kernel.h>

namespace Spindle
{
	class DisplayTask
	{
	public:
		// The task must exist for as long as the program runs.
		explicit DisplayTask(const device *aDisplay) noexcept;
		DisplayTask(const DisplayTask &) = delete;
		DisplayTask(DisplayTask &&) = delete;
		DisplayTask &operator=(const DisplayTask &) = delete;
		DisplayTask &operator=(DisplayTask &&) = delete;
		~DisplayTask() = default;

		void Start();

		// Never waits. Only the last view counts. Call it from one thread only.
		void Publish(const View &aView);

	private:
		static constexpr std::size_t stackSize{3072U};

		static void Run(void *aTask, void *, void *) noexcept;
		[[noreturn]] void Draw();
		[[nodiscard]] bool Prepare();
		[[nodiscard]] bool Show(const Screen &aScreen);
		void Report(bool anIsShown);

		K_KERNEL_STACK_MEMBER(myStack, stackSize);
		k_thread myThread{};
		k_msgq myQueue{};
		const device *myDisplay;
		View myQueueBuffer;
		View myPublished;
		bool myIsPublished{false};
		bool myIsPrepared{false};
		bool myIsFailureReported{false};
	};
}

#endif
