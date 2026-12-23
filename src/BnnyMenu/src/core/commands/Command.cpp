#include "core/util/Joaat.hpp"
#include "Command.hpp"
#include "Commands.hpp"

namespace BnnyMenu
{
	Command::Command(std::string name, std::string label, std::string description, int num_args) :
	    m_Name(name),
	    m_Label(label),
	    m_Description(description),
	    m_NumArgs(num_args),
	    m_Hash(Joaat(name))
	{
		Commands::AddCommand(this);
	}

	void Command::Call()
	{
		if (!InvokeGuarded(this))
			LOG(WARNING) << "command " << m_Name << " faulted";
	}

	bool Command::InvokeGuarded(Command* command)
	{
		__try
		{
			command->OnCall();
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	void Command::MarkDirty()
	{
		Commands::MarkDirty();
	}
}