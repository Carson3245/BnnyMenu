#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace BnnyMenu
{
	struct GeoInfo
	{
		std::string Country;
		std::string Region;
		std::string City;
		std::string Isp;
	};

	class GeoIp
	{
	public:
		// Completed lookup for this address, if one exists.
		static std::optional<GeoInfo> Get(std::string_view ip);

		// True while a lookup for this address is in flight. The draw path
		// needs this to tell a lookup that is still running from one that
		// already failed, so the row does not say "resolving" forever.
		static bool IsPending(std::string_view ip);

		// Queues a lookup once per address. Called from the draw path, so it
		// never blocks; the request runs on the lookup worker. A failed lookup
		// is queued again after a minute.
		static void Request(std::string_view ip);

		// Joins the lookup worker. Called before the image unloads so no
		// detached thread is left executing code in freed pages.
		static void Shutdown();
	};
}
