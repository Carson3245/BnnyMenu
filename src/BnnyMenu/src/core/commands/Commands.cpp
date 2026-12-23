#include "Commands.hpp"
#include "Command.hpp"
#include "BoolCommand.hpp"
#include "LoopedCommand.hpp"
#include "core/backend/ScriptMgr.hpp"

namespace
{
	bool TickGuarded(BnnyMenu::LoopedCommand* command)
	{
		__try
		{
			command->Tick();
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	bool InitGuarded(BnnyMenu::BoolCommand* command)
	{
		__try
		{
			command->Initialize();
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}
}

namespace BnnyMenu
{
	Commands::Commands() :
	    IStateSerializer("commands")
	{
	}

	void Commands::RunScript()
	{
		Commands::EnableBoolCommands();
		while (g_Running)
		{
			Commands::RunLoopedCommands();
			ScriptMgr::Yield();
		}
	}

	void Commands::AddCommandImpl(Command* command)
	{
		m_Commands.insert({command->GetHash(), command});
	}

	void Commands::AddBoolCommandImpl(BoolCommand* command)
	{
		m_BoolCommands.push_back(command);
	}

	void Commands::AddLoopedCommandImpl(LoopedCommand* command)
	{
		m_LoopedCommands.push_back(command);
	}

	void Commands::RemoveCommandImpl(Command* command)
	{
		if (!command)
			return;

		m_Commands.erase(command->GetHash());
		
		std::erase(m_BoolCommands, dynamic_cast<BoolCommand*>(command));
		std::erase(m_LoopedCommands, dynamic_cast<LoopedCommand*>(command));
	}

	void Commands::EnableBoolCommandsImpl()
	{
		for (auto& command : m_BoolCommands)
		{
			if (!command->GetState())
				continue;

			if (!InitGuarded(command))
			{
				LOG(WARNING) << "command " << command->GetName() << " faulted on enable; disabling it";
				command->SetState(false);
			}
		}
	}

	void Commands::RunLoopedCommandsImpl()
	{
		for (auto& command : m_LoopedCommands)
		{
			if (!command->GetState() || !command->IsReady())
				continue;

			// One bad native must not stop every other toggle. The faulting
			// command is switched off; its OnDisable runs on the fiber pool.
			if (!TickGuarded(command))
			{
				LOG(WARNING) << "command " << command->GetName() << " faulted; disabling it";
				command->SetState(false);
			}
		}
	}

	Command* Commands::GetCommandImpl(joaat_t hash)
	{
		if (auto it = m_Commands.find(hash); it != m_Commands.end())
			return it->second;
		return nullptr;
	}

	void Commands::SaveStateImpl(nlohmann::json& state)
	{
		for (auto& command : m_Commands)
		{
			if (!command.second->ShouldSaveState())
				continue;

			if (!state.contains(command.second->GetName()))
				state[command.second->GetName()] = nlohmann::json::object();

			command.second->SaveState(state[command.second->GetName()]);
		}
	}

	void Commands::LoadStateImpl(nlohmann::json& state)
	{
		for (auto& command : m_Commands)
		{
			if (!command.second->ShouldSaveState())
				continue;

			if (state.contains(command.second->GetName()))
				command.second->LoadState(state[command.second->GetName()]);
		}
	}

	void Commands::ShutdownImpl()
	{
		for (auto& command : m_LoopedCommands)
			if (command->GetState())
				command->Shutdown();
	}
}