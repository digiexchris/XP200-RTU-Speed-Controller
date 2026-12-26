// SPDX-License-Identifier: MIT

#include "web/webserver.hpp"

#include "service/textbuffer.hpp"

#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace Spindle
{
	namespace
	{
		constexpr std::size_t maxRequestSize{4200U}; // a 4 KB part of a firmware, and its position
		constexpr std::size_t maxReplySize{6144U};
		constexpr std::size_t keyLength{16U};
		constexpr std::string_view keyHeader{"X-Key"};
		constexpr http_status tooLarge{HTTP_413_PAYLOAD_TOO_LARGE};

		// Zephyr handles one request at a time, and sends each reply before the next one.
		Site *theSite{nullptr};
		TextBuffer<maxRequestSize> request;
		TextBuffer<maxReplySize> reply;
		TextBuffer<keyLength> key;

		void Forget()
		{
			request.Clear();
			key.Clear();
		}

		void TakeKey(const http_request_ctx &aRequest)
		{
			for (std::uint32_t i{0U}; i < static_cast<std::uint32_t>(aRequest.header_count); ++i)
			{
				const std::string_view name{aRequest.headers[static_cast<std::size_t>(i)].name};
				if (name == keyHeader)
				{
					key.Clear();
					key.Write(std::string_view{aRequest.headers[static_cast<std::size_t>(i)].value});
				}
			}
		}

		int Handle(http_client_ctx *aClient, http_transaction_status aStatus, const http_request_ctx *aRequest, http_response_ctx *aResponse, void *)
		{
			if ((aStatus == HTTP_SERVER_TRANSACTION_ABORTED) || (aStatus == HTTP_SERVER_TRANSACTION_COMPLETE))
			{
				Forget();
				return 0;
			}
			TakeKey(*aRequest);
			request.Write(std::string_view{reinterpret_cast<const char *>(aRequest->data), aRequest->data_len});
			if (aStatus == HTTP_SERVER_REQUEST_DATA_FINAL)
			{
				reply.Clear();
				if (request.IsFull())
				{
					aResponse->status = tooLarge;
				}
				else
				{
					const std::string_view url{reinterpret_cast<const char *>(aClient->url_buffer)};
					const std::string_view path{url.substr(0U, url.find('?'))};
					aResponse->status = static_cast<http_status>(theSite->Respond(path, key.GetText(), request.GetText(), reply));
				}
				aResponse->body = reinterpret_cast<const std::uint8_t *>(reply.GetText().data());
				aResponse->body_len = reply.GetText().size();
				aResponse->final_chunk = true;
			}
			return 0;
		}

		constexpr std::uint8_t page[] = {
#include "index.html.gz.inc"
		};

		http_resource_detail_static pageDetail{
			.common = {.bitmask_of_supported_http_methods = BIT(HTTP_GET),
					   .type = HTTP_RESOURCE_TYPE_STATIC,
					   .path_len = 0,
					   .content_encoding = "gzip",
					   .content_type = "text/html; charset=utf-8"},
			.static_data = page,
			.static_data_len = sizeof(page)};

		// Everything else. Only POST, with a header that other web sites can't add.
		http_resource_detail_dynamic siteDetail{
			.common = {.bitmask_of_supported_http_methods = BIT(HTTP_POST),
					   .type = HTTP_RESOURCE_TYPE_DYNAMIC,
					   .path_len = 0,
					   .content_encoding = nullptr,
					   .content_type = "text/plain; charset=utf-8"},
			.cb = &Handle,
			.holder = nullptr,
			.user_data = nullptr};

		std::uint16_t port{CONFIG_PANEL_WEB_PORT};
	}
}

HTTP_SERVER_REGISTER_HEADER_CAPTURE(keyHeaderCapture, "X-Key");
HTTP_SERVICE_DEFINE(panel_service, NULL, &Spindle::port, CONFIG_HTTP_SERVER_MAX_CLIENTS, 4, NULL, &Spindle::siteDetail.common, NULL);
HTTP_RESOURCE_DEFINE(pageResource, panel_service, "/", &Spindle::pageDetail);

namespace Spindle
{
	bool StartWebServer(Site &aSite)
	{
		theSite = &aSite;
		return http_server_start() == 0;
	}
}
