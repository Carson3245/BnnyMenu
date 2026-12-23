#include "game/backend/Self.hpp"
#include "game/features/players/gift/GiftClaim.hpp"
#include "game/features/players/gift/GiftRp.hpp"
#include "game/features/players/gift/GiftWeapon.hpp"
#include "game/hooks/Hooks.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/network/netGameEvent.hpp"
#include "types/script/globals/GPBD_FM_3.hpp"
#include "types/script/globals/GlobalPlayerBD.hpp"
#include "types/script/ScriptEvent.hpp"
#include "core/scripting/LuaManager.hpp"
#include "core/scripting/LuaUtils.hpp"
#include "core/util/Joaat.hpp"

namespace BnnyMenu::Hooks
{
	static bool CheckLuaScripts(Player player, CScriptedGameEvent& event)
	{
		return LuaManager::DispatchEvent(MenuEvent::ScriptedGameEventReceived, [player, &event](lua_State* state)
		{
			Lua::CreateObject<BnnyMenu::Player>(state, player);

			lua_newtable(state);
			auto length = event.m_ArgsSize / 8;
			for (int i = 0; i < length; i++)
			{
				lua_pushinteger(state, i == 0 ? (ptrdiff_t)(int)event.m_Args[i] : event.m_Args[i]);
				lua_rawseti(state, -2, i + 1);
			}

			return 2;
		}, true);
	}

	bool Network::HandleScriptedGameEvent(Player player, CScriptedGameEvent& event)
	{
		if (!CheckLuaScripts(player, event))
			return false;

		SCRIPT_EVENT* script_event = reinterpret_cast<SCRIPT_EVENT*>(event.m_Args);

		switch (static_cast<ScriptEventIndex>(script_event->GetEventIndex()))
		{
		case ScriptEventIndex::Bounty:
		{
			SCRIPT_EVENT_BOUNTY* bounty = static_cast<SCRIPT_EVENT_BOUNTY*>(script_event);

			if (event.m_ArgsSize != SCRIPT_EVENT_BOUNTY::GetSize())
			{
				//player.AddDetection();
				return false;
			}

			if (bounty->Target == Self::GetPlayer().GetId())
			{
				return false;
			}

			break;
		}
		case ScriptEventIndex::SendTextLabelSMS:
		{
			//player.AddDetection();
			return false;
		}
		case ScriptEventIndex::CeoKick:
		{
			if (player.GetId() != GPBD_FM_3::Get()->Entries[Self::GetPlayer().GetId()].BossGoon.Boss)
			{
				LOGF(WARNING, "Blocked CEO kick from {}", player.GetName());
				return false;
			}

			break;
		}
		case ScriptEventIndex::VehicleKick:
		{
			// PIM_RFMOC: the handler removes the receiver from the seat. Only a
			// script host has business sending it to us.
			LOGF(WARNING, "Blocked vehicle kick from {}", player.GetName());
			return false;
		}
		case ScriptEventIndex::NetworkBail:
		{
			// The handler calls NETWORK_BAIL(16, 0, 0) on the receiver. A forged
			// one is a one-packet session drop.
			LOGF(WARNING, "Blocked network bail from {}", player.GetName());
			return false;
		}
		case ScriptEventIndex::KickFromInterior:
		{
			// Sets the receiver's ped health to max and moves them out of the
			// interior; used as a kick primitive.
			LOGF(WARNING, "Blocked interior kick from {}", player.GetName());
			return false;
		}
		case ScriptEventIndex::InteriorControl:
		{
			SCRIPT_EVENT_SEND_TO_INTERIOR* interior_control = static_cast<SCRIPT_EVENT_SEND_TO_INTERIOR*>(script_event);

			if (interior_control->Interior < 0 || interior_control->Interior >= static_cast<int>(eSimpleInteriorIndex::SIMPLE_INTERIOR_MAX)) // the upper bound will change after an update
			{
				// null function kick
				return false;
			}

			if (!interior_control->GoonsOnly)
			{
				// send to interior
				return false;
			}

			break;
		}
		case ScriptEventIndex::GiftClaim:
		{
			// Menu-to-menu only; no game script reads this index. The handler
			// checks the magic, the peer, the receiver toggle, and the net id
			// of the seat before it opens the local reward transaction.
			if (event.m_ArgsSize != SCRIPT_EVENT_GIFT_CLAIM::GetSize())
				return false;

			Features::HandleRemoteGiftClaim(player, reinterpret_cast<SCRIPT_EVENT_GIFT_CLAIM*>(script_event));
			return false;
		}
		case ScriptEventIndex::RpGift:
		{
			if (event.m_ArgsSize != SCRIPT_EVENT_RP_GIFT::GetSize())
				return false;

			Features::HandleRemoteRpGift(player, reinterpret_cast<SCRIPT_EVENT_RP_GIFT*>(script_event));
			return false;
		}
		case ScriptEventIndex::WeaponGift:
		{
			if (event.m_ArgsSize != SCRIPT_EVENT_WEAPON_GIFT::GetSize())
				return false;

			Features::HandleRemoteWeaponGift(player, reinterpret_cast<SCRIPT_EVENT_WEAPON_GIFT*>(script_event));
			return false;
		}
		default:
			break;
		}

		return true;
	}
}