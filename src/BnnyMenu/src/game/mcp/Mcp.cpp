#include "Mcp.hpp"
#include "McpUtil.hpp"

#include "core/backend/FiberPool.hpp"
#include "core/logger/LogHelper.hpp"

#include <WinSock2.h>
#include <WS2tcpip.h>

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#pragma comment(lib, "Ws2_32.lib")

namespace BnnyMenu::Mcp
{
	namespace
	{
		constexpr size_t k_MaxLine    = 4u << 20;
		constexpr int k_MaxClients    = 4;
		constexpr int k_SelectTickMs  = 100;

		std::atomic<bool> g_Running{false};
		std::atomic<bool> g_Stop{false};
		std::atomic<uint64_t> g_Handled{0};
		uint16_t g_Port = 0;
		SOCKET g_Listen = INVALID_SOCKET;
		std::thread g_Accept;

		// One live client. Done is set by the client thread on exit so the
		// accept loop can join and drop the entry; without the prune the table
		// only grows and the cap turns into a lifetime connection budget.
		struct ClientEntry
		{
			std::thread Thread;
			std::shared_ptr<std::atomic<bool>> Done;
			SOCKET Socket = INVALID_SOCKET;
		};

		std::mutex g_ClientsMutex;
		std::vector<ClientEntry> g_Clients;

		std::mutex g_ToolsMutex;
		std::vector<ToolSpec> g_Tools;

		std::mutex g_ErrorMutex;
		std::string g_LastError;

		void RecordError(std::string text)
		{
			std::lock_guard lock(g_ErrorMutex);
			g_LastError = std::move(text);
			LOG(WARNING) << "MCP: " << g_LastError;
		}

		bool EnsureWsa()
		{
			static std::once_flag once;
			static bool ok = false;
			std::call_once(once, []
			{
				WSADATA data{};
				ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
			});
			return ok;
		}

		std::string Dump(const json& value)
		{
			return value.dump(-1, ' ', false, json::error_handler_t::replace);
		}

		json MakeResult(const json& id, json result)
		{
			return json{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
		}

		json MakeError(const json& id, int code, std::string message)
		{
			return json{{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", std::move(message)}}}};
		}

		json TextResult(std::string text, bool is_error)
		{
			return json{
			    {"content", json::array({{{"type", "text"}, {"text", std::move(text)}}})},
			    {"isError", is_error},
			};
		}

		bool SendAll(SOCKET sock, const char* data, size_t len)
		{
			size_t sent = 0;
			while (sent < len)
			{
				const int n = ::send(sock, data + sent, static_cast<int>(len - sent), 0);
				if (n <= 0)
					return false;
				sent += static_cast<size_t>(n);
			}
			return true;
		}

		ToolSpec* FindTool(const std::string& name)
		{
			for (auto& spec : g_Tools)
			{
				if (spec.Name == name)
					return &spec;
			}
			return nullptr;
		}

		json HandleToolsList(const json& id)
		{
			json tools = json::array();
			for (auto& spec : g_Tools)
			{
				tools.push_back(json{
				    {"name", spec.Name},
				    {"description", spec.Description},
				    {"inputSchema", spec.InputSchema},
				});
			}
			return MakeResult(id, json{{"tools", tools}});
		}

		json HandleToolsCall(const json& id, const json& params)
		{
			if (!params.is_object())
				return MakeError(id, -32602, "params must be an object");

			const std::string name = params.value("name", std::string{});
			if (name.empty())
				return MakeError(id, -32602, "missing tool name");

			const json args = params.contains("arguments") && params["arguments"].is_object() ? params["arguments"] : json::object();

			ToolSpec* spec = FindTool(name);
			if (!spec)
				return MakeError(id, -32602, "unknown tool: " + name);

			try
			{
				json value = spec->Handler ? spec->Handler(args) : json::object();
				return MakeResult(id, TextResult(Dump(value), false));
			}
			catch (const McpError& e)
			{
				return MakeResult(id, TextResult(e.Message, true));
			}
			catch (const std::exception& e)
			{
				return MakeResult(id, TextResult(std::string("tool threw: ") + e.what(), true));
			}
			catch (...)
			{
				return MakeResult(id, TextResult("tool faulted", true));
			}
		}

		json HandleRequest(const json& req)
		{
			if (!req.is_object())
				return MakeError(nullptr, -32600, "request must be an object");

			const json id = req.contains("id") ? req["id"] : json(nullptr);
			const std::string method = req.value("method", std::string{});
			if (method.empty())
				return MakeError(id, -32600, "missing method");

			const json params = req.contains("params") && req["params"].is_object() ? req["params"] : json::object();

			if (method == "initialize")
			{
				return MakeResult(id, json{
				    {"protocolVersion", "2024-11-05"},
				    {"capabilities", {{"tools", json::object()}}},
				    {"serverInfo", {{"name", "bnnymenu-gta"}, {"version", "1.0.0"}}},
				});
			}
			if (method == "ping")
				return MakeResult(id, json::object());
			if (method == "tools/list")
				return HandleToolsList(id);
			if (method == "tools/call")
				return HandleToolsCall(id, params);
			if (method == "resources/list" || method == "prompts/list")
				return MakeResult(id, json{{"tools", json::array()}, {"resources", json::array()}, {"prompts", json::array()}});
			if (method == "shutdown")
				return MakeResult(id, nullptr);

			// Any notifications/* call is a notification: no reply is sent.
			if (method.rfind("notifications/", 0) == 0)
				return nullptr;

			return MakeError(id, -32601, "method not found: " + method);
		}

		// Reads one newline-terminated frame. Returns false when the peer closed
		// or the server is stopping. A select() with a short timeout keeps the
		// loop responsive to Stop() without touching the socket from elsewhere.
		bool NextLine(SOCKET sock, std::string& pending, std::string& line)
		{
			for (;;)
			{
				const size_t nl = pending.find('\n');
				if (nl != std::string::npos)
				{
					line = pending.substr(0, nl);
					pending.erase(0, nl + 1);
					if (!line.empty() && line.back() == '\r')
						line.pop_back();
					return !line.empty();
				}

				if (pending.size() > k_MaxLine)
					return false;

				fd_set set;
				FD_ZERO(&set);
				FD_SET(sock, &set);
				timeval tv{0, k_SelectTickMs * 1000};

				const int ready = ::select(0, &set, nullptr, nullptr, &tv);
				if (g_Stop.load())
					return false;
				if (ready == 0)
					continue;
				if (ready < 0)
					return false;

				char buffer[8192];
				const int n = ::recv(sock, buffer, sizeof(buffer), 0);
				if (n <= 0)
					return false;

				pending.append(buffer, static_cast<size_t>(n));
			}
		}

		void ClientLoop(SOCKET sock, std::shared_ptr<std::atomic<bool>> done)
		{
			std::string pending;
			std::string line;

			while (!g_Stop.load() && NextLine(sock, pending, line))
			{
				json request;
				try
				{
					request = json::parse(line);
				}
				catch (const std::exception& e)
				{
					const auto text = Dump(MakeError(nullptr, -32700, e.what())) + "\n";
					if (!SendAll(sock, text.data(), text.size()))
						break;
					continue;
				}

				json reply = request.is_array() ? json::array() : json(nullptr);
				if (request.is_array())
				{
					for (auto& item : request)
					{
						json one = HandleRequest(item);
						if (!one.is_null())
							reply.push_back(std::move(one));
					}
				}
				else
				{
					reply = HandleRequest(request);
				}

				// Notifications produce no reply and no frame.
				if (reply.is_null())
					continue;

				g_Handled++;
				const auto text = Dump(reply) + "\n";
				if (!SendAll(sock, text.data(), text.size()))
					break;
			}

			closesocket(sock);
			if (done)
				done->store(true);
		}

		void AcceptLoop()
		{
			while (!g_Stop.load())
			{
				fd_set set;
				FD_ZERO(&set);
				FD_SET(g_Listen, &set);
				timeval tv{0, k_SelectTickMs * 1000};

				const int ready = ::select(0, &set, nullptr, nullptr, &tv);
				if (g_Stop.load())
					break;
				if (ready <= 0)
					continue;

				sockaddr_in addr{};
				int addr_len = sizeof(addr);
				const SOCKET client = ::accept(g_Listen, reinterpret_cast<sockaddr*>(&addr), &addr_len);
				if (client == INVALID_SOCKET)
				{
					if (g_Stop.load())
						break;
					continue;
				}

				std::lock_guard lock(g_ClientsMutex);

				// Reap finished clients first: a closed probe must not hold a
				// slot. Join happens here, on this thread, so the entry can be
				// erased safely.
				for (auto it = g_Clients.begin(); it != g_Clients.end();)
				{
					if (it->Done && it->Done->load())
					{
						if (it->Thread.joinable())
							it->Thread.join();
						it = g_Clients.erase(it);
					}
					else
					{
						++it;
					}
				}

				if (static_cast<int>(g_Clients.size()) >= k_MaxClients)
				{
					closesocket(client);
					continue;
				}

				auto done = std::make_shared<std::atomic<bool>>(false);
				ClientEntry entry;
				entry.Socket = client;
				entry.Done = done;
				entry.Thread = std::thread([client, done] { ClientLoop(client, done); });
				g_Clients.push_back(std::move(entry));
				LOG(INFO) << "MCP: client connected";
			}
		}
	}

	void Server::Register(ToolSpec spec)
	{
		std::lock_guard lock(g_ToolsMutex);
		for (auto& existing : g_Tools)
		{
			if (existing.Name == spec.Name)
			{
				existing = std::move(spec);
				return;
			}
		}
		g_Tools.push_back(std::move(spec));
	}

	std::vector<std::string> Server::ToolNames()
	{
		std::lock_guard lock(g_ToolsMutex);
		std::vector<std::string> names;
		names.reserve(g_Tools.size());
		for (auto& spec : g_Tools)
			names.push_back(spec.Name);
		return names;
	}

	bool Server::IsRunning()
	{
		return g_Running.load();
	}

	uint16_t Server::Port()
	{
		return g_Port;
	}

	uint64_t Server::RequestsHandled()
	{
		return g_Handled.load();
	}

	std::string Server::LastError()
	{
		std::lock_guard lock(g_ErrorMutex);
		return g_LastError;
	}

	void Server::Start(uint16_t port)
	{
		if (g_Running.exchange(true))
			return;

		g_Stop = false;
		RegisterTools();

		if (!EnsureWsa())
		{
			RecordError("WSAStartup failed");
			g_Running = false;
			return;
		}

		g_Listen = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (g_Listen == INVALID_SOCKET)
		{
			RecordError("socket() failed " + std::to_string(WSAGetLastError()));
			g_Running = false;
			return;
		}

		BOOL reuse = TRUE;
		setsockopt(g_Listen, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

		sockaddr_in addr{};
		addr.sin_family      = AF_INET;
		addr.sin_port        = htons(port);
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

		if (::bind(g_Listen, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR)
		{
			RecordError("bind to 127.0.0.1:" + std::to_string(port) + " failed " + std::to_string(WSAGetLastError()));
			closesocket(g_Listen);
			g_Listen = INVALID_SOCKET;
			g_Running = false;
			return;
		}

		if (::listen(g_Listen, 8) == SOCKET_ERROR)
		{
			RecordError("listen() failed " + std::to_string(WSAGetLastError()));
			closesocket(g_Listen);
			g_Listen = INVALID_SOCKET;
			g_Running = false;
			return;
		}

		// Port 0 asks the stack for a free port; report what it picked so a test
		// harness can read it from the log or from the health tool.
		sockaddr_in bound{};
		int bound_len = sizeof(bound);
		if (getsockname(g_Listen, reinterpret_cast<sockaddr*>(&bound), &bound_len) == 0)
			g_Port = ntohs(bound.sin_port);
		else
			g_Port = port;

		g_Accept = std::thread(AcceptLoop);

		LOG(INFO) << "MCP: listening on 127.0.0.1:" << g_Port << " with " << ToolNames().size() << " tools";
	}

	void Server::Stop()
	{
		if (!g_Running.exchange(false))
			return;

		g_Stop = true;

		if (g_Accept.joinable())
			g_Accept.join();

		if (g_Listen != INVALID_SOCKET)
		{
			closesocket(g_Listen);
			g_Listen = INVALID_SOCKET;
		}

		std::lock_guard lock(g_ClientsMutex);
		for (auto& entry : g_Clients)
		{
			if (entry.Socket != INVALID_SOCKET)
			{
				::shutdown(entry.Socket, SD_BOTH);
				closesocket(entry.Socket);
				entry.Socket = INVALID_SOCKET;
			}
		}
		for (auto& entry : g_Clients)
		{
			if (entry.Thread.joinable())
				entry.Thread.join();
		}
		g_Clients.clear();
		g_Handled = 0;

		LOG(INFO) << "MCP: stopped after " << g_Handled.load() << " requests";
	}

	json Server::Dispatch(const json& request)
	{
		return HandleRequest(request);
	}

	json CallOnGameThread(std::function<json()> fn, std::chrono::milliseconds timeout)
	{
		struct Gate
		{
			std::mutex Mutex;
			std::condition_variable Cv;
			bool Done = false;
			json Result;
			std::string Error;
		};

		auto gate = std::make_shared<Gate>();

		FiberPool::Push([gate, fn = std::move(fn)] {
			try
			{
				gate->Result = fn ? fn() : json::object();
			}
			catch (const McpError& e)
			{
				gate->Error = e.Message;
			}
			catch (const std::exception& e)
			{
				gate->Error = e.what();
			}
			catch (...)
			{
				gate->Error = "unknown fault in tool body";
			}

			{
				std::lock_guard lock(gate->Mutex);
				gate->Done = true;
			}
			gate->Cv.notify_all();
		});

		std::unique_lock lock(gate->Mutex);
		if (!gate->Cv.wait_for(lock, timeout, [&] { return gate->Done; }))
			throw McpError("game thread did not run the call inside " + std::to_string(timeout.count()) + " ms (loading screen, or the fiber pool is stalled)");

		if (!gate->Error.empty())
			throw McpError(gate->Error);

		return gate->Result;
	}

	json Elide(json value, size_t array_cap)
	{
		if (value.is_array() && value.size() > array_cap)
		{
			json items = json::array();
			for (size_t i = 0; i < array_cap; i++)
				items.push_back(std::move(value[i]));
			return json{{"truncated", true}, {"count", value.size()}, {"items", std::move(items)}};
		}
		return value;
	}

	namespace Args
	{
		int64_t Int(const json& obj, const char* key, int64_t def, int64_t lo, int64_t hi)
		{
			int64_t value = def;
			if (obj.contains(key))
			{
				if (obj[key].is_number_integer())
					value = obj[key].get<int64_t>();
				else if (obj[key].is_number_float())
					value = static_cast<int64_t>(obj[key].get<double>());
				else if (obj[key].is_string())
					value = static_cast<int64_t>(FromHex(obj[key].get<std::string>()));
			}
			return std::clamp(value, lo, hi);
		}

		double Number(const json& obj, const char* key, double def, double lo, double hi)
		{
			double value = def;
			if (obj.contains(key) && obj[key].is_number())
				value = obj[key].get<double>();
			return std::clamp(value, lo, hi);
		}

		bool Bool(const json& obj, const char* key, bool def)
		{
			return obj.contains(key) && obj[key].is_boolean() ? obj[key].get<bool>() : def;
		}

		std::string Str(const json& obj, const char* key, std::string def, size_t max_len)
		{
			if (!obj.contains(key) || !obj[key].is_string())
				return def;
			auto text = obj[key].get<std::string>();
			if (text.size() > max_len)
				text.resize(max_len);
			return text;
		}
	}
}
