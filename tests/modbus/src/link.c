// SPDX-License-Identifier: MIT

#include "link.h"

#include <zephyr/device.h>
#include <zephyr/drivers/serial/uart_emul.h>
#include <zephyr/init.h>

static const struct device *const panel = DEVICE_DT_GET(DT_NODELABEL(panel_uart));
static const struct device *const drive = DEVICE_DT_GET(DT_NODELABEL(drive_uart));

// The emulated UART expects a device for each child node. Modbus doesn't make one.
DEVICE_DT_DEFINE(DT_NODELABEL(panel_modbus), NULL, NULL, NULL, NULL, POST_KERNEL, 99, NULL);
DEVICE_DT_DEFINE(DT_NODELABEL(drive_modbus), NULL, NULL, NULL, NULL, POST_KERNEL, 99, NULL);

struct Link link_state;

static void Forward(const struct device *from, size_t size, void *user_data)
{
	uint8_t byte;

	ARG_UNUSED(size);
	ARG_UNUSED(user_data);

	while (uart_emul_get_tx_data(from, &byte, 1) == 1)
	{
		if (from == panel && link_state.sentCount < sizeof(link_state.sent))
		{
			link_state.sent[link_state.sentCount++] = byte;
		}
		if (link_state.isCut || (from == drive && link_state.isReplyLost))
		{
			continue;
		}
		if (from == drive && link_state.isReplyCorrupt)
		{
			byte ^= 0x10;
		}
		uart_emul_put_rx_data(from == panel ? drive : panel, &byte, 1);
	}
}

static int ConnectLink(void)
{
	uart_emul_callback_tx_data_ready_set(panel, Forward, NULL);
	uart_emul_callback_tx_data_ready_set(drive, Forward, NULL);
	return 0;
}

SYS_INIT(ConnectLink, POST_KERNEL, 99);
