// SPDX-License-Identifier: MIT

// Real requests over the loopback interface.

#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/ztest.h>

#include "web/webserver.hpp"

#include <string>

using Spindle::Answer;
using Spindle::Gears;
using Spindle::Message;
using Spindle::Preferences;
using Spindle::Snapshot;

namespace
{
	constexpr std::uint16_t port{8080U};

	class FakeHost final : public Spindle::Host, public Spindle::Backend
	{
	public:
		FakeHost() { static_cast<void>(Spindle::SetPassword(myPreferences.myPagePassword, "my secret")); }

		Answer Ask(Message &, std::uint32_t &) override { return Answer::NoReply; }
		bool Give(Spindle::Order, std::int16_t) override { return true; }
		bool Save(const Spindle::Changes &) override { return true; }
		Spindle::Changes GetChanges() override { return Spindle::Changes{}; }
		Snapshot GetSnapshot() override
		{
			Snapshot snapshot{};
			snapshot.myView.myState = Spindle::State::Setup;
			return snapshot;
		}
		Backend &GetBackend() override { return *this; }
		bool SetGears(const Gears &) override { return true; }
		Preferences GetPreferences() override { return myPreferences; }
		bool Store(const Preferences &) override { return true; }
		void WriteNetworks(Spindle::Sink &) override {}
		void NoteUse() override {}
		std::uint32_t ReadLog(std::uint32_t aPosition, Spindle::Sink &) override { return aPosition; }
		bool WriteFirmware(std::uint32_t aPosition, std::string_view someBytes) override
		{
			myFirmware.resize(aPosition);
			myFirmware += someBytes;
			return true;
		}
		bool FinishFirmware() override { return true; }
		void NoteLogin() override {}
		void Restart() override {}
		std::uint64_t MakeKey() override { return 0x0123456789ABCDEFU; }
		std::uint32_t GetTimeMs() override { return k_uptime_get_32(); }
		std::string_view GetVersion() override { return "1.2.3"; }

		Preferences myPreferences{};
		std::string myFirmware{};
	};

	FakeHost host{};
	Spindle::Site site{host};

	int Connect()
	{
		net_sockaddr_in address{};
		address.sin_family = NET_AF_INET;
		address.sin_port = net_htons(port);
		zsock_inet_pton(NET_AF_INET, "127.0.0.1", &address.sin_addr);
		const int connection{zsock_socket(NET_AF_INET, NET_SOCK_STREAM, NET_IPPROTO_TCP)};
		zassert_true(connection >= 0);
		const timeval timeout{3, 0};
		zassert_ok(zsock_setsockopt(connection, ZSOCK_SOL_SOCKET, ZSOCK_SO_RCVTIMEO, &timeout, sizeof(timeout)));
		zassert_ok(zsock_connect(connection, reinterpret_cast<net_sockaddr *>(&address), sizeof(address)), "%d", errno);
		return connection;
	}

	void Send(int aConnection, std::string_view aText)
	{
		while (!aText.empty())
		{
			const ssize_t count{zsock_send(aConnection, aText.data(), aText.size(), 0)};
			zassert_true(count > 0, "%d", errno);
			aText.remove_prefix(static_cast<std::size_t>(count));
		}
	}

	// Everything until the server closes the connection.
	std::string Receive(int aConnection)
	{
		std::string text{};
		char buffer[256];
		ssize_t count{0};
		while ((count = zsock_recv(aConnection, buffer, sizeof(buffer), 0)) > 0)
		{
			text.append(buffer, static_cast<std::size_t>(count));
		}
		return text;
	}

	std::string MakeRequest(std::string_view aMethod, std::string_view aPath, std::string_view aBody, std::string_view aKey)
	{
		std::string request{aMethod};
		request += " ";
		request += aPath;
		request += " HTTP/1.1\r\nHost: panel\r\nConnection: close\r\nContent-Length: " + std::to_string(aBody.size());
		if (!aKey.empty())
		{
			request += "\r\nX-Key: ";
			request += aKey;
		}
		request += "\r\n\r\n";
		request += aBody;
		return request;
	}

	std::string Ask(std::string_view aPath, std::string_view aBody, std::string_view aKey = "0123456789ABCDEF", std::string_view aMethod = "POST")
	{
		const int connection{Connect()};
		Send(connection, MakeRequest(aMethod, aPath, aBody, aKey));
		const std::string text{Receive(connection)};
		zsock_close(connection);
		return text;
	}

	bool Has(const std::string &aText, std::string_view aPart) { return aText.find(aPart) != std::string::npos; }

	void *Setup()
	{
		zassert_true(Spindle::StartWebServer(site));
		k_msleep(100);
		return nullptr;
	}

	void Before(void *)
	{
		zassert_true(Has(Ask("/login", "my secret", ""), "0123456789ABCDEF"));
	}
}

ZTEST_SUITE(server, nullptr, Setup, Before, nullptr, nullptr);

ZTEST(server, test_page)
{
	const std::string reply{Ask("/", "", "", "GET")};
	zassert_true(Has(reply, "HTTP/1.1 200"), "%s", reply.c_str());
	zassert_true(Has(reply, "Content-Encoding: gzip"));
	zassert_true(Has(reply, "text/html"));
	zassert_true(Has(reply, "\x1F\x8B"));
}

ZTEST(server, test_key_is_needed)
{
	zassert_true(Has(Ask("/state", "", ""), "HTTP/1.1 401"));
	const std::string reply{Ask("/state", "")};
	zassert_true(Has(reply, "HTTP/1.1 200"), "%s", reply.c_str());
	zassert_true(Has(reply, "\"state\":\"setup\""));
	zassert_true(Has(Ask("/state", "", "", "GET"), "HTTP/1.1 405"), "another site can make a browser send this");
}

ZTEST(server, test_status_codes)
{
	zassert_true(Has(Ask("/nonsense", ""), "HTTP/1.1 404"));
	zassert_true(Has(Ask("/run", "nonsense"), "HTTP/1.1 400"));
	zassert_true(Has(Ask("/login", "wrong", ""), "HTTP/1.1 403"));
}

ZTEST(server, test_large_requests)
{
	std::string part(4096U, 'x');
	part[1000] = '\0';
	part.back() = 'z';
	zassert_true(Has(Ask("/firmware", "00000000" + part), "HTTP/1.1 200"));
	zassert_true(host.myFirmware == part);

	const std::string reply{Ask("/firmware", "00000000" + std::string(6000U, 'y'))};
	zassert_true(Has(reply, "HTTP/1.1 413"), "%s", reply.c_str());
	zassert_true(host.myFirmware == part, "not even a part of it is used");
	zassert_true(Has(Ask("/state", ""), "HTTP/1.1 200"), "works again");
}

ZTEST(server, test_broken_connection)
{
	const int connection{Connect()};
	const std::string request{MakeRequest("POST", "/run", "help", "0123456789ABCDEF")};
	Send(connection, std::string_view{request}.substr(0U, request.size() - 2U));
	k_msleep(50);
	zsock_close(connection);
	k_msleep(100);
	const std::string reply{Ask("/run", "nonsense")};
	zassert_true(Has(reply, "Unknown command"), "%s", reply.c_str());
}

ZTEST(server, test_long_answer)
{
	const std::string reply{Ask("/run", "help")};
	zassert_true(Has(reply, "help - "));
	zassert_true(Has(reply, "restarted - "), "%s", reply.c_str());
}
