// SPDX-License-Identifier: MIT

#ifndef WEB_WEBSERVER_HPP
#define WEB_WEBSERVER_HPP

// Connects the site to Zephyr's web server, which has a thread of its own with the lowest
// priority.

#include "service/site.hpp"

namespace Spindle
{
	// The site must exist for as long as the program runs.
	[[nodiscard]] bool StartWebServer(Site &aSite);
}

#endif
