#include "GiftRp.hpp"

#include "GiftClaim.hpp"
#include "core/commands/IntCommand.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/Self.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/gta/Stats.hpp"
#include "game/pointers/Pointers.hpp"

#include <algorithm>

namespace BnnyMenu::Features
{
	static IntCommand _GiftRpAmount{"giftrpamount", "RP Amount", "RP added per gift. The receiving client applies it to its own character.", 100, 10000000, 10000};

	// CHAR_SET_RP_GIFT_ADMIN is the game's own writer for the local character:
	// set it to the new total and the rank follows on the next save. The
	// broadcast RP is the base; the rank stat is the fallback while the
	// broadcast entry is still empty.
	static void AwardLocalRp(int amount)
	{
		// The character's total RP. MPX_CHAR_SET_RP_GIFT_ADMIN is the stat the
		// write below touches and holds the same total, so it is the only
		// safe fallback when the freemode block is not populated yet.
		int current = Self::GetPlayer().GetRP();
		if (current <= 0)
			current = Stats::GetInt("MPX_CHAR_SET_RP_GIFT_ADMIN");

		Stats::SetInt("MPX_CHAR_SET_RP_GIFT_ADMIN", current + amount);
	}

	class GiveRp : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			if (!player.IsValid())
				return;

			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Give RP", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			const int amount = _GiftRpAmount.GetState();
			if (amount <= 0)
				return;

			if (player.IsLocal())
			{
				AwardLocalRp(amount);
				Notifications::Show("Give RP",
				    std::format("+{} RP set on your character. Earn a little RP before you switch session so the save keeps it.", amount),
				    NotificationType::Success,
				    12000);
				return;
			}

			SendRemoteRpGift(player, amount);
		}
	};

	static GiveRp _GiveRp{"giverp", "Give RP", "Sends RP to the selected player. Their client applies it when Accept Remote Gifts is on; RP is owned by the receiving account, so the sender cannot write it directly."};

	bool HandleRemoteRpGift(Player sender, SCRIPT_EVENT_RP_GIFT* event)
	{
		if (!event || event->Magic != kRpGiftMagic)
			return false;

		if (event->Sender != sender.GetId())
			return false;

		if (!AcceptsRemoteGifts() || !*Pointers.IsSessionStarted)
			return false;

		const int amount = std::clamp(static_cast<int>(event->Amount), 1, 10000000);
		AwardLocalRp(amount);

		Notifications::Show("RP Gift",
		    std::format("{} sent you {} RP.", sender.GetName(), amount),
		    NotificationType::Success,
		    12000);
		return true;
	}

	void SendRemoteRpGift(Player target, int amount)
	{
		if (!target.IsValid() || target.IsLocal())
			return;

		SCRIPT_EVENT_RP_GIFT event{};
		event.Magic  = kRpGiftMagic;
		event.Sender = Self::GetPlayer().GetId();
		event.Amount = amount;
		event.Send(target.GetId());

		Notifications::Show("Give RP",
		    std::format("RP gift sent to {}. They need Accept Remote Gifts on.", target.GetName()),
		    NotificationType::Info,
		    12000);
	}
}
