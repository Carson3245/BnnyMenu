#include "core/commands/IntCommand.hpp"
#include "core/commands/ListCommand.hpp"
#include "core/commands/LoopedCommand.hpp"
#include "core/backend/ScriptMgr.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/Players.hpp"
#include "game/backend/Self.hpp"
#include "game/backend/Tunables.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/ScriptGlobal.hpp"
#include "game/gta/Scripts.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/script/types.hpp"

#include <algorithm>
#include <chrono>
#include <deque>
#include <random>

namespace BnnyMenu::Features
{
	static IntCommand _GiftCashAmount{"giftcashamount", "Cash Amount", "Cash per gift. A burst splits it into bags; each bag pays up to the game's per-pickup cap.", 100, 1000000, 10000};

	// Remote path. Job share hands the amount to the game's own share
	// transaction; pickup bags spawn an ambient pickup at the target's feet.
	// 0 = job share, 1 = pickup bags.
	static ListCommand _GiftRoute{"giftroute", "Gift Route", "Remote gift path. Job share runs the game's share transaction and reaches a stock client; pickup bags spawn here and pay this client only.", {{0, "Job share"}, {1, "Pickup bags"}}, 0};

	// freemode clamps a collected money pickup in func_25957. The money case
	// has three branches:
	//
	// - pickup hash == PICKUP_MONEY_PAPER_BAG: SERVICE_EARN_AMBIENT_PICKUP,
	//   clamped to Global_262145.f_7203
	// - model == func_13566(1) (p_poly_bag_01_s): SERVICE_EARN_HOLDUPS,
	//   clamped to Global_262145.f_167
	// - any other model: SERVICE_EARN_AMBIENT_MUGGING, clamped to
	//   Global_262145.f_8679 when the pickup event carries its f_7 flag,
	//   otherwise f_7203
	//
	// A pickup created through CREATE_AMBIENT_PICKUP does not carry f_7, so it
	// lands on f_7203 whatever model it names. Measured live on 1.0.1158.16:
	// f_167 2500, f_7203 2000, f_8679 10000; a 20000 bag paid $2000 for the
	// poly bag, the briefcase and the paper bag alike. The effective cap is
	// therefore f_7203, not f_167; sizing the burst against f_167 overstates
	// each bag by $500.
	constexpr int kTunableBase    = 0x40001; // 262145
	constexpr int kPolyBagCapCell = 167;     // SERVICE_EARN_HOLDUPS clamp
	constexpr int kGenericCapCell = 7203;    // clamp for a native-created pickup

	static int TunableInt(int cell, int fallback)
	{
		ScriptGlobal global = ScriptGlobal(kTunableBase).At(cell);
		if (!global.CanAccess())
			return fallback;

		const int value = *global.As<int*>();
		return value > 0 && value <= 100000 ? value : fallback;
	}

	static int AmbientPickupCap()
	{
		return TunableInt(kGenericCapCell, 2000);
	}

	// A local target takes the game's own pickup award: it lands in the wallet
	// without a pickup entity and needs no second client.
	static bool AwardLocalCash(int amount)
	{
		auto thread = Scripts::FindScriptThread("freemode"_J);
		if (!thread)
			return false;

		Scripts::RunAsScript(thread, [amount] {
			MONEY::NETWORK_EARN_FROM_PICKUP(amount);
		});
		return true;
	}

	// Job-share route. Measured live on 1.0.1158.16 (pid 26572, base
	// 0x7FF7577C0000): NETWORK_CAN_SHARE_JOB_CASH() returns 1 and
	// SETTINGFORCASHSHARE reads 0, not the -1 sentinel. The receiver's
	// freemode runs NETWORK_RECEIVE_PLAYER_JOBSHARE_CASH against its own
	// wallet, so this is the route that reaches a stock client. A single
	// share is capped by CAP_MAX_AMOUNT_CASH_TO_SHARE (50000 live); the
	// sender chunks above it.
	static int ShareCap()
	{
		if (auto cell = Tunables::GetTunable("CAP_MAX_AMOUNT_CASH_TO_SHARE"_J))
		{
			const int value = *cell->As<int*>();
			if (value > 0 && value <= 1000000)
				return value;
		}
		return 50000;
	}

	static bool SendJobShare(Player player, int amount)
	{
		if (!player.IsValid() || player.IsLocal())
			return false;

		if (!MONEY::NETWORK_CAN_SHARE_JOB_CASH())
			return false;

		const int cap = std::clamp(ShareCap(), 1, 1000000);

		GAMER_HANDLE handle{};
		NETWORK::NETWORK_HANDLE_FROM_PLAYER(player.GetId(), &handle, 13);

		for (int left = amount; left > 0; left -= cap)
		{
			MONEY::NETWORK_GIVE_PLAYER_JOBSHARE_CASH(std::min(left, cap), &handle);
			ScriptMgr::Yield(std::chrono::milliseconds(120));
		}

		return true;
	}

	// The holdup branch in func_25957 matches the pickup model against
	// p_poly_bag_01_s on the collecting client. The model has to be resident
	// when CREATE_AMBIENT_PICKUP runs: without it the engine falls back to the
	// default pickup prop, the collection event names that model, and the bag
	// pays through the f_7203 branch even though the call asked for the bag.
	// The holdup code in freemode requests the same model before it spawns.
	static void EnsureBagModel()
	{
		const Hash model = "p_poly_bag_01_s"_J;
		if (STREAMING::HAS_MODEL_LOADED(model))
			return;

		STREAMING::REQUEST_MODEL(model);
		for (int i = 0; i < 50 && !STREAMING::HAS_MODEL_LOADED(model); i++)
			ScriptMgr::Yield(std::chrono::milliseconds(10));
	}

	// The bag freemode itself drops. func_25957 only credits a money pickup
	// whose model matches p_poly_bag_01_s for PICKUP_MONEY_VARIABLE; a raw
	// money case or a bag with model 0 reaches the handler, fails that compare
	// and pays the f_7203 branch. The collection event is the engine's ambient
	// pickup event, so the target's own client runs the earn transaction.
	//
	// The pickup's owner field is this client: the money branch in func_23874
	// pays only when the event's player equals PLAYER_ID() on the collecting
	// client, so a stock remote client collecting this bag gets $0.
	static Pickup SpawnCashBag(Ped ped, int value, std::mt19937& rng)
	{
		if (!ped)
			return 0;

		EnsureBagModel();

		std::uniform_real_distribution<float> offset(-1.2f, 1.2f);
		const auto pos = ped.GetPosition();

		return OBJECT::CREATE_AMBIENT_PICKUP("PICKUP_MONEY_VARIABLE"_J,
		    pos.x + offset(rng),
		    pos.y + offset(rng),
		    pos.z + 0.2f,
		    0,
		    value,
		    "p_poly_bag_01_s"_J,
		    false,
		    true);
	}

	class GiveCash : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			if (!player.IsValid())
				return;

			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Give Cash", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			const int amount = _GiftCashAmount.GetState();
			if (amount <= 0)
				return;

			if (player.IsLocal())
			{
				if (AwardLocalCash(amount))
					Notifications::Show("Give Cash", std::format("${} added.", amount), NotificationType::Success);
				else
					Notifications::Show("Give Cash", "The freemode script is not running yet.", NotificationType::Error);
				return;
			}

			if (_GiftRoute.GetState() == 0)
			{
				if (SendJobShare(player, amount))
					Notifications::Show("Give Cash",
					    std::format("Job share of ${} sent to {} in chunks of ${}.", amount, player.GetName(), std::clamp(ShareCap(), 1, 1000000)),
					    NotificationType::Success,
					    12000);
				else
					Notifications::Show("Give Cash", "The share route refused: the local player cannot share job cash right now.", NotificationType::Error, 12000);
				return;
			}

			auto ped = player.GetPed();
			if (!ped)
			{
				Notifications::Show("Give Cash", "The player has no ped.", NotificationType::Error);
				return;
			}

			// A money pickup created from this client pays through the
			// f_7203 branch on the collecting client, whatever prop it names;
			// the holdup ceiling only applies to the model check freemode's own
			// shop-robbery bag satisfies. Size every bag against f_7203 so the
			// counter in the notification matches what lands in the wallet.
			const int cap  = AmbientPickupCap();
			const int bags = std::clamp((amount + cap - 1) / cap, 1, 32);
			const int each = std::clamp(amount / bags, 1, cap);

			std::mt19937 rng{std::random_device{}()};
			int dropped = 0;

			for (int i = 0; i < bags; i++)
			{
				if (SpawnCashBag(ped, each, rng))
					dropped++;

				if ((i & 3) == 3)
					ScriptMgr::Yield(std::chrono::milliseconds(40));
			}

			Notifications::Show("Give Cash",
			    std::format("{} bags of ${} dropped for {} (${} this burst; a bag pays ${} and only to this client; a stock target collects $0).",
			        dropped,
			        each,
			        player.GetName(),
			        dropped * each,
			        cap),
			    dropped ? NotificationType::Success : NotificationType::Error,
			    15000);
		}
	};

	static GiveCash _GiveCash{"givecash", "Give Cash", "Sends cash to the selected player. Local goes to your own wallet. Remote follows Gift Route: job share pays a stock client, pickup bags pay this client only."};

	// Continuous version. The selected player gets a bag every quarter second;
	// old bags are removed under a fixed ceiling so the object pool stays sane.
	// Pickup route only: the bags pay this client, not a stock target.
	class CashDrop : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		std::deque<Pickup> m_Pickups{};
		std::chrono::steady_clock::time_point m_NextDrop{};
		std::mt19937 m_Rng{std::random_device{}()};

		virtual void OnTick() override
		{
			if (!*Pointers.IsSessionStarted)
				return;

			auto target = Players::GetSelected();
			if (!target.IsValid())
				return;

			auto ped = target.GetPed();
			if (!ped)
				return;

			const auto now = std::chrono::steady_clock::now();
			if (now < m_NextDrop)
				return;
			m_NextDrop = now + std::chrono::milliseconds(250);

			while (!m_Pickups.empty()
			    && (!OBJECT::GET_PICKUP_OBJECT(m_Pickups.front()) || OBJECT::HAS_PICKUP_BEEN_COLLECTED(m_Pickups.front())))
				m_Pickups.pop_front();

			if (m_Pickups.size() >= 40)
			{
				OBJECT::REMOVE_PICKUP(m_Pickups.front());
				m_Pickups.pop_front();
			}

			const int value = std::max(1, std::min(_GiftCashAmount.GetState(), AmbientPickupCap()));
			if (auto pickup = SpawnCashBag(ped, value, m_Rng))
				m_Pickups.push_back(pickup);
		}

		virtual void OnDisable() override
		{
			for (auto pickup : m_Pickups)
				OBJECT::REMOVE_PICKUP(pickup);
			m_Pickups.clear();
		}
	};

	static CashDrop _CashDrop{"cashdrop", "Cash Drop", "Drops money bags at the selected player every quarter second. Bags spawn on this client and pay this client only; a stock target collects $0."};
}
