#pragma once
#include "core/util/Joaat.hpp"

#include <nlohmann/json.hpp>


namespace BnnyMenu
{
	class Command
	{
	private:
		int m_NumArgs = 0; // TODO: currently unused
		static bool InvokeGuarded(Command* command);

	protected:
		virtual void OnCall() = 0;
		void MarkDirty();
		std::string m_Name;
		std::string m_Label;
		std::string m_Description;
		joaat_t m_Hash;

	public:
		Command(std::string name, std::string label, std::string description, int num_args = 0);
		virtual ~Command() = default;
		void Call();

		// Lua-created commands override this so runtime commands don't leave entries behind in the config file.
		virtual bool ShouldSaveState() const
		{
			return true;
		}

		virtual void SaveState(nlohmann::json& value) {};
		virtual void LoadState(nlohmann::json& value) {};

		// The command palette needs to know whether a call flips a state or
		// runs once, without RTTI on a manually mapped image.
		virtual bool IsToggle()
		{
			return false;
		}

		virtual bool GetToggleState()
		{
			return false;
		}

		virtual void SetToggleState(bool state)
		{
		}

		const std::string& GetName()
		{
			return m_Name;
		}

		const std::string& GetLabel()
		{
			return m_Label;
		}

		const std::string& GetDescription()
		{
			return m_Description;
		}

		joaat_t GetHash()
		{
			return m_Hash;
		}
	};
}