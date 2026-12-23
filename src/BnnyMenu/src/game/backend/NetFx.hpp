#pragma once

#include "types/rage/vector.hpp"

namespace BnnyMenu::NetFx
{
	// Spawns a networked vehicle at the point and detonates it, so the blast is
	// carried by the sync tree and every client in the session renders it.
	// Runs on a fiber; yields while the model streams.
	void ExplosionAt(const rage::fvector3& position);
}
