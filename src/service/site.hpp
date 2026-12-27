// SPDX-License-Identifier: MIT

#ifndef SERVICE_SITE_HPP
#define SERVICE_SITE_HPP

// What the web page may ask for, and who may ask it. No Zephyr and no hardware.
//
// Everything but the page itself needs a key, which the page gets for the password. It
// sends it in a header of its own, so that another web site can't use it.

#include "service/commands.hpp"
#include "service/gears.hpp"
#include "service/preferences.hpp"
#include "service/session.hpp"
#include "service/sink.hpp"

#include <cstdint>
#include <string_view>

namespace Spindle
{
	// The HTTP status codes.
	enum class Status : std::uint16_t
	{
		Done = 200,
		Refused = 400, // the text says why
		LoggedOut = 401,
		Forbidden = 403,
		Unknown = 404,
		NotNow = 423, // Zephyr itself sends 409 while it is busy with another request
		TooManyTries = 429
	};

	// What the site needs from the rest of the program. The calls may wait.
	class Host
	{
	public:
		Host() = default;
		Host(const Host &) = delete;
		Host(Host &&) = delete;
		Host &operator=(const Host &) = delete;
		Host &operator=(Host &&) = delete;

		[[nodiscard]] virtual Backend &GetBackend() = 0;
		[[nodiscard]] virtual bool SetGears(const Gears &someGears) = 0;

		[[nodiscard]] virtual Preferences GetPreferences() = 0;
		[[nodiscard]] virtual bool Store(const Preferences &somePreferences) = 0;
		// See NetworkList::Write.
		virtual void WriteNetworks(Sink &aSink) = 0;
		// Someone is using the page.
		virtual void NoteUse() = 0;

		// Writes what was logged after this position. Returns the next position.
		[[nodiscard]] virtual std::uint32_t ReadLog(std::uint32_t aPosition, Sink &aSink) = 0;

		// The parts of a new firmware come in order. The first one starts again.
		[[nodiscard]] virtual bool WriteFirmware(std::uint32_t aPosition, std::string_view someBytes) = 0;
		[[nodiscard]] virtual bool FinishFirmware() = 0;
		virtual void NoteLogin() = 0; // the firmware works
		virtual void Restart() = 0;	  // after the reply

		[[nodiscard]] virtual std::uint64_t MakeKey() = 0; // random
		[[nodiscard]] virtual std::uint32_t GetTimeMs() = 0;
		[[nodiscard]] virtual std::string_view GetVersion() = 0;

	protected:
		~Host() = default; // never deleted through this class
	};

	class Site
	{
	public:
		// The host must outlive the site.
		explicit Site(Host &aHost);

		// Answers a request. The key is empty if there was none.
		[[nodiscard]] Status Respond(std::string_view aPath, std::string_view aKey, std::string_view aBody, Sink &aSink);

	private:
		[[nodiscard]] Status LogIn(std::string_view aPassword, Sink &aSink);
		[[nodiscard]] Status ChangePassword(std::string_view aBody, Sink &aSink);
		[[nodiscard]] Status Change(std::string_view aPath, std::string_view aBody, Sink &aSink);
		void StartSession(Sink &aSink);
		[[nodiscard]] bool IsIdle();

		Host *myHost;
		Sessions mySessions{};
	};
}

#endif
