#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace BnnyMenu::Mcp
{
	using json = nlohmann::json;

	// Thrown by a tool body. The message is what the caller sees in the MCP
	// content block; the JSON-RPC envelope stays a normal result with
	// isError=true so a client can branch without parsing error codes.
	struct McpError
	{
		std::string Message;
		explicit McpError(std::string message) :
		    Message(std::move(message))
		{
		}
	};

	struct ToolSpec
	{
		std::string Name;
		std::string Description;
		json InputSchema;
		std::function<json(const json&)> Handler;
	};

	// Loopback JSON-RPC 2.0 listener. One request per line, one response per
	// line. The socket threads never touch the game: every tool body is posted
	// to a FiberPool fiber, which runs on the script thread's schedule with a
	// script TLS context already installed.
	class Server
	{
	public:
		static void Start(uint16_t port = 48211);
		static void Stop();
		static bool IsRunning();
		static uint16_t Port();

		static void Register(ToolSpec spec);
		static std::vector<std::string> ToolNames();
		static json Dispatch(const json& request);

		static uint64_t RequestsHandled();
		static std::string LastError();
	};

	// Fills the tool table. Called by Server::Start before the listener binds,
	// so the accept loop reads an immutable table.
	void RegisterTools();

	// Posts fn to a FiberPool fiber and blocks the caller until it finishes.
	// Throws McpError on timeout or on an exception thrown inside fn. A call
	// that does not return inside the timeout almost always means the game is
	// on a loading screen with no script tick.
	json CallOnGameThread(std::function<json()> fn, std::chrono::milliseconds timeout = std::chrono::milliseconds(8000));

	namespace Args
	{
		int64_t Int(const json& obj, const char* key, int64_t def, int64_t lo, int64_t hi);
		double Number(const json& obj, const char* key, double def, double lo, double hi);
		bool Bool(const json& obj, const char* key, bool def);
		std::string Str(const json& obj, const char* key, std::string def = {}, size_t max_len = 4096);
	}

	// Leaves a small result alone; wraps an oversized array as
	// {truncated,count,items} so a pool walk cannot stall the encoder.
	json Elide(json value, size_t array_cap = 2048);
}
