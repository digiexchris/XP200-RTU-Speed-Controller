// SPDX-License-Identifier: MIT

#ifndef LINK_H
#define LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

	// The RS-485 cable between the panel and the simulated drive.
	struct Link
	{
		uint8_t sent[256]; // what the panel sent since the last reset
		size_t sentCount;
		bool isCut;
		bool isReplyLost;
		bool isReplyCorrupt;
	};

	extern struct Link link_state;

#ifdef __cplusplus
}
#endif

#endif
