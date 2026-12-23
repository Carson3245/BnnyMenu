#include "LuaLibrary.hpp"
#include "LuaManager.hpp"

namespace BnnyMenu
{
	LuaLibrary::LuaLibrary()
	{
		LuaManager::RegisterLibrary(this);
	}
}