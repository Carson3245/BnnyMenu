#include "core/commands/Command.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/GarageStore.hpp"
#include "game/backend/Self.hpp"

namespace BnnyMenu::Features
{
	class StoreCurrentVehicle : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			auto vehicle = Self::GetVehicle();
			if (!vehicle)
			{
				Notifications::Show("Garage", "Get in the vehicle first.", NotificationType::Error);
				return;
			}

			std::string reason;
			if (!Garage::StoreVehicle(vehicle, &reason))
			{
				Notifications::Show("Garage", reason, NotificationType::Error);
				return;
			}

			Notifications::Show("Garage",
			                    "Registered as yours. Drive into an owned garage with a free slot to save it.",
			                    NotificationType::Success);
		}
	};

	static StoreCurrentVehicle _StoreCurrentVehicle{"storevehicle", "Store Current Vehicle", "Registers the vehicle you are in as your personal vehicle and points a free garage slot at it. The garage accepts it without the purchase prompt."};
}
