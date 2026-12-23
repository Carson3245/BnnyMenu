#include "GeoIp.hpp"

#include <nlohmann/json.hpp>

#include <windows.h>
#include <winhttp.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_set>

#pragma comment(lib, "winhttp.lib")

namespace BnnyMenu
{
	namespace
	{
		// A refused lookup is queued again after this long. The free endpoint
		// answers one request per address and rejects a burst, so a single
		// refusal must not clear the row for the whole session.
		constexpr auto kRetryAfter = std::chrono::minutes(1);

		struct Entry
		{
			bool Pending = false;
			std::optional<GeoInfo> Info;
			std::chrono::steady_clock::time_point RetryAt{};
		};

		std::mutex g_Mutex;
		std::map<std::string, Entry> g_Entries;

		std::wstring Widen(std::string_view text)
		{
			if (text.empty())
				return {};

			const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
			std::wstring wide(size, L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
			return wide;
		}

		std::optional<GeoInfo> Query(const std::string& ip)
		{
			const std::wstring path = L"/json/" + Widen(ip) + L"?fields=status,message,country,regionName,city,isp";

			HINTERNET session = WinHttpOpen(L"BnnyMenu/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
			if (!session)
				return std::nullopt;

			WinHttpSetTimeouts(session, 2000, 2000, 3000, 3000);

			std::optional<GeoInfo> result;
			if (HINTERNET connect = WinHttpConnect(session, L"ip-api.com", INTERNET_DEFAULT_HTTP_PORT, 0))
			{
				if (HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr,
				                                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0))
				{
					if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
					                       WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
					    WinHttpReceiveResponse(request, nullptr))
					{
						std::string body;
						DWORD available = 0;
						while (WinHttpQueryDataAvailable(request, &available) && available > 0 && body.size() < 8192)
						{
							std::string chunk(available, '\0');
							DWORD read = 0;
							if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0)
								break;
							body.append(chunk.data(), read);
						}

						try
						{
							const auto json = nlohmann::json::parse(body);
							if (json.value("status", "") == "success")
							{
								GeoInfo info;
								info.Country = json.value("country", "");
								info.Region = json.value("regionName", "");
								info.City = json.value("city", "");
								info.Isp = json.value("isp", "");
								result = std::move(info);
							}
						}
						catch (...)
						{
						}
					}

					WinHttpCloseHandle(request);
				}

				WinHttpCloseHandle(connect);
			}

			WinHttpCloseHandle(session);
			return result;
		}

		// One owned worker instead of one detached thread per address. The
		// queue is drained in order, the thread has a join point, and a
		// hundred players cannot create a hundred WinHTTP clients at once.
		class Worker
		{
		public:
			Worker() :
			    m_Thread([this] { Run(); })
			{
			}

			void Push(const std::string& address)
			{
				{
					std::lock_guard lock(m_Mutex);
					if (m_Stop || !m_Queued.insert(address).second)
						return;
					m_Queue.push_back(address);
				}
				m_Cv.notify_one();
			}

			void Stop()
			{
				{
					std::lock_guard lock(m_Mutex);
					if (m_Stop)
						return;
					m_Stop = true;
				}
				m_Cv.notify_all();

				if (m_Thread.joinable())
					m_Thread.join();
			}

		private:
			void Run()
			{
				for (;;)
				{
					std::string address;
					{
						std::unique_lock lock(m_Mutex);
						m_Cv.wait(lock, [this] { return m_Stop || !m_Queue.empty(); });
						if (m_Stop)
							return;

						address = std::move(m_Queue.front());
						m_Queue.pop_front();
						m_Queued.erase(address);
					}

					std::optional<GeoInfo> info;
					try
					{
						info = Query(address);
					}
					catch (...)
					{
					}

					std::lock_guard lock(g_Mutex);
					if (auto it = g_Entries.find(address); it != g_Entries.end())
					{
						it->second.Pending = false;
						if (info)
							it->second.Info = std::move(info);
						else
							it->second.RetryAt = std::chrono::steady_clock::now() + kRetryAfter;
					}
				}
			}

			std::mutex m_Mutex;
			std::condition_variable m_Cv;
			std::deque<std::string> m_Queue;
			std::unordered_set<std::string> m_Queued;
			bool m_Stop = false;
			std::thread m_Thread;
		};

		Worker*& WorkerSlot()
		{
			static Worker* worker = nullptr;
			return worker;
		}

		Worker& GetWorker()
		{
			auto& slot = WorkerSlot();
			if (!slot)
				slot = new Worker();
			return *slot;
		}
	}

	std::optional<GeoInfo> GeoIp::Get(std::string_view ip)
	{
		std::lock_guard lock(g_Mutex);
		if (auto it = g_Entries.find(std::string(ip)); it != g_Entries.end())
			return it->second.Info;
		return std::nullopt;
	}

	bool GeoIp::IsPending(std::string_view ip)
	{
		std::lock_guard lock(g_Mutex);
		if (auto it = g_Entries.find(std::string(ip)); it != g_Entries.end())
			return it->second.Pending;
		return false;
	}

	void GeoIp::Request(std::string_view ip)
	{
		if (ip.empty())
			return;

		const std::string address(ip);

		{
			std::lock_guard lock(g_Mutex);
			auto& entry = g_Entries[address];
			if (entry.Pending || entry.Info)
				return;

			// A failed lookup waits out the retry window; a new address does
			// not wait at all.
			if (entry.RetryAt.time_since_epoch().count() != 0 && std::chrono::steady_clock::now() < entry.RetryAt)
				return;

			entry.Pending = true;
		}

		try
		{
			GetWorker().Push(address);
		}
		catch (...)
		{
			// Thread or queue allocation failed. Clear the claim so a later
			// frame can retry instead of showing "looking up" forever.
			std::lock_guard lock(g_Mutex);
			if (auto it = g_Entries.find(address); it != g_Entries.end())
			{
				it->second.Pending = false;
				it->second.RetryAt = std::chrono::steady_clock::now() + kRetryAfter;
			}
		}
	}

	void GeoIp::Shutdown()
	{
		auto& slot = WorkerSlot();
		if (!slot)
			return;

		slot->Stop();
		delete slot;
		slot = nullptr;
	}
}
