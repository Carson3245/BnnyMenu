#include "GiftWeapon.hpp"

#include "GiftClaim.hpp"
#include "core/commands/IntCommand.hpp"
#include "core/commands/StringCommand.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/Self.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Ped.hpp"
#include "game/pointers/Pointers.hpp"

#include <algorithm>
#include <format>

namespace BnnyMenu::Features
{
	static StringCommand _GiftWeaponName{"giftweaponname", "Weapon", "Weapon hash name to gift, e.g. WEAPON_CARBINERIFLE. The picker in the Gift category writes it.", "WEAPON_CARBINERIFLE"};
	static IntCommand _GiftWeaponAmmo{"giftweaponammo", "Ammo", "Ammo the weapon carries when it lands. A menu recipient gets it directly; a stock recipient collects the pickup.", 1, 9999, 250};

	// The flag bits freemode sets on its own weapon drop: bits 0, 3, 4 and 12
	// of the pickup address. The pickup is an ambient object any player can
	// walk over, which is the stock-client route.
	constexpr int kDropPickupFlags = 1 | 8 | 16 | 4096;

	static bool GiveLocalWeapon(Hash weapon, int ammo)
	{
		auto ped = Self::GetPed();
		if (!ped)
			return false;

		WEAPON::GIVE_WEAPON_TO_PED(ped.GetHandle(), weapon, ammo, false, true);
		return true;
	}

	// Drops the weapon as an ambient pickup beside the target, the same call
	// freemode makes when a player drops a weapon: the pickup networks to
	// every client, and the client that walks over it hands out the weapon.
	static Pickup DropWeaponPickup(Ped ped, Hash weapon, int ammo)
	{
		if (!ped)
			return 0;

		const Hash pickup = OBJECT::GET_PICKUP_TYPE_FROM_WEAPON_HASH(weapon);
		if (!pickup)
			return 0;

		const auto pos    = ped.GetPosition();
		// Same clearance constants freemode passes before its own drop.
		const Vector3 safe = OBJECT::GET_SAFE_PICKUP_COORDS(pos.x, pos.y, pos.z, 1.2f, 1.5f);

		return OBJECT::CREATE_AMBIENT_PICKUP(pickup,
		    safe.x,
		    safe.y,
		    safe.z + 0.15f,
		    kDropPickupFlags,
		    std::clamp(ammo, 1, 9999),
		    0,
		    false,
		    true);
	}

	class GiveWeapon : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			if (!player.IsValid())
				return;

			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Give Weapon", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			const std::string weaponName = _GiftWeaponName.GetString();
			const Hash weapon            = Joaat(weaponName);

			if (weapon == "WEAPON_UNARMED"_J || !WEAPON::IS_WEAPON_VALID(weapon))
			{
				Notifications::Show("Give Weapon", "Unknown weapon: " + weaponName, NotificationType::Error);
				return;
			}

			const int ammo = std::clamp(_GiftWeaponAmmo.GetState(), 1, 9999);

			if (player.IsLocal())
			{
				if (GiveLocalWeapon(weapon, ammo))
					Notifications::Show("Give Weapon", weaponName + " given with " + std::to_string(ammo) + " ammo.", NotificationType::Success);
				return;
			}

			auto ped = player.GetPed();
			if (!ped)
			{
				Notifications::Show("Give Weapon", "The player has no ped.", NotificationType::Error);
				return;
			}

			// Both routes go out together: the pickup is the stock-client
			// path, the event is the instant path for a client running this
			// menu with Accept Remote Gifts on. Whichever lands first wins;
			// the other is harmless.
			const Pickup pickup = DropWeaponPickup(ped, weapon, ammo);
			const bool sent     = SendRemoteWeaponGift(player, weapon, ammo);

			if (!pickup && !sent)
			{
				Notifications::Show("Give Weapon", weaponName + " has no pickup type and the player could not be addressed.", NotificationType::Error);
				return;
			}

			Notifications::Show("Give Weapon",
			    std::format("{} dropped for {}. A client running this menu with Accept Remote Gifts gets it at once; a stock client collects the pickup at their feet.",
			        weaponName,
			        player.GetName()),
			    NotificationType::Info,
			    15000);
		}
	};

	static GiveWeapon _GiveWeapon{"giveweapon", "Give Weapon", "Hands the selected weapon to the player. A menu client receives it directly; a stock client collects the weapon pickup dropped beside them."};

	bool HandleRemoteWeaponGift(Player sender, SCRIPT_EVENT_WEAPON_GIFT* event)
	{
		if (!event || event->Magic != kWeaponGiftMagic)
			return false;

		if (event->Sender != sender.GetId())
			return false;

		if (!AcceptsRemoteGifts() || !*Pointers.IsSessionStarted)
			return false;

		const Hash weapon = static_cast<Hash>(event->Weapon);
		if (weapon == "WEAPON_UNARMED"_J || !WEAPON::IS_WEAPON_VALID(weapon))
			return false;

		const int ammo = std::clamp(static_cast<int>(event->Ammo), 1, 9999);
		if (!GiveLocalWeapon(weapon, ammo))
			return false;

		Notifications::Show("Weapon Gift",
		    std::string(sender.GetName()) + " sent you a weapon.",
		    NotificationType::Success,
		    12000);
		return true;
	}

	bool SendRemoteWeaponGift(Player target, Hash weapon, int ammo)
	{
		if (!target.IsValid() || target.IsLocal())
			return false;

		SCRIPT_EVENT_WEAPON_GIFT event{};
		event.Magic  = kWeaponGiftMagic;
		event.Sender = Self::GetPlayer().GetId();
		event.Weapon = weapon;
		event.Ammo   = ammo;
		event.Send(target.GetId());
		return true;
	}
}
