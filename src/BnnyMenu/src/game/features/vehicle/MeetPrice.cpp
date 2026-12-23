#include "core/commands/LoopedCommand.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/gta/ScriptGlobal.hpp"

namespace BnnyMenu::Features
{
	// am_mp_car_meet_property, func_8346 is the price the meet asks for a car:
	//
	//     amount = func_8421(...) + mods;
	//     value  = func_8347(&state);            // float
	//     if (value != 0f)
	//         amount = CEIL(amount * ((100f - ABSF(value)) / 100f));
	//
	// func_8347 calls the function pointer parked in state.f_9, which
	// func_8539 initialises to func_8698, which returns Global_262145.f_31156
	// (tunable cell 31156). The arithmetic is float, so the cell is written as
	// a float: 100.0f scales every price - base and mods - to zero.
	//
	// The purchase path is untouched: func_8290 still submits the gameserver
	// transaction and func_8278 still writes the garage entry, both with an
	// amount of 0, so the car is granted the same way a paid one is.
	constexpr int kTunableBase      = 0x40001; // Global_262145
	constexpr int kMeetDiscountCell = 31156;

	class FreeMeetPurchase : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		std::uint32_t m_Original = 0;
		bool m_Captured          = false;

		static ScriptGlobal Cell()
		{
			return ScriptGlobal(kTunableBase).At(kMeetDiscountCell);
		}

		virtual void OnEnable() override
		{
			auto cell = Cell();
			if (!cell.CanAccess())
				return;

			m_Original = *cell.As<std::uint32_t*>();
			m_Captured = true;
		}

		virtual void OnTick() override
		{
			auto cell = Cell();
			if (!cell.CanAccess())
				return;

			*cell.As<float*>() = 100.0f;
		}

		virtual void OnDisable() override
		{
			if (!m_Captured)
				return;

			auto cell = Cell();
			if (cell.CanAccess())
				*cell.As<std::uint32_t*>() = m_Original;

			m_Captured = false;
		}
	};

	static FreeMeetPurchase _FreeMeetPurchase{"meetfree", "Free Meet Purchase", "Sets the LS Car Meet discount to 100% on this client. func_8346 scales the price by (100 - Global_262145.f_31156) / 100, so every purchase - base and mods - costs $0 while the transaction and the garage write still run."};
}
