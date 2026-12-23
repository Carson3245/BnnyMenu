#include "NetFx.hpp"

#include "core/backend/ScriptMgr.hpp"
#include "core/util/Joaat.hpp"
#include "game/gta/Natives.hpp"
#include "game/pointers/Pointers.hpp"

namespace BnnyMenu::NetFx
{
	void ExplosionAt(const rage::fvector3& position)
	{
		// A compact car is the cheapest networked vehicle to spawn, and its
		// death state is a sync-tree event every client applies.
		const auto model = "blista"_J;
		if (!STREAMING::IS_MODEL_IN_CDIMAGE(model))
			return;

		for (int i = 0; i < 40 && !STREAMING::HAS_MODEL_LOADED(model); i++)
		{
			STREAMING::REQUEST_MODEL(model);
			ScriptMgr::Yield();
		}

		if (!STREAMING::HAS_MODEL_LOADED(model))
			return;

		// The spectate patch is the same one Vehicle::Create applies; without
		// it a networked create can be refused while the camera is detached.
		Pointers.SpectatePatch->Apply();
		const int veh = VEHICLE::CREATE_VEHICLE(model, position.x, position.y, position.z, 0.f, true, true, false);
		Pointers.SpectatePatch->Restore();

		if (!veh)
			return;

		ENTITY::SET_ENTITY_AS_MISSION_ENTITY(veh, true, true);
		VEHICLE::SET_VEHICLE_ENGINE_ON(veh, true, true, true);
		VEHICLE::EXPLODE_VEHICLE(veh, true, false);

		STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(model);
	}
}
