#include "LuaResource.hpp"
#include "LuaManager.hpp"

namespace BnnyMenu
{
	void LuaResourceType::Register()
	{
		m_Index = LuaManager::RegisterResourceType(this);
	}
}