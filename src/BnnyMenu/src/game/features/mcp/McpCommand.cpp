#include "core/commands/BoolCommand.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/mcp/Mcp.hpp"

namespace BnnyMenu::Features
{
	class McpServerCommand : public BoolCommand
	{
	public:
		McpServerCommand() :
		    BoolCommand("mcpserver", "MCP Server", "Loopback JSON-RPC control surface on 127.0.0.1:48211. Start is also called at load, so the toggle is for stopping and restarting the listener.")
		{
		}

	protected:
		void OnEnable() override
		{
			Mcp::Server::Start(48211);
			const auto ok = Mcp::Server::IsRunning();
			Notifications::Show("MCP", ok ? "Listening on 127.0.0.1:" + std::to_string(Mcp::Server::Port()) : "Failed: " + Mcp::Server::LastError(),
			    ok ? NotificationType::Success : NotificationType::Error,
			    8000);
		}

		void OnDisable() override
		{
			Mcp::Server::Stop();
			Notifications::Show("MCP", "Listener stopped.", NotificationType::Info, 5000);
		}
	};

	static McpServerCommand _McpServerCommand;
}
