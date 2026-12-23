#pragma once
#include "../types.hpp"

namespace rage
{
	class scrThread;
}

struct VEHICLE_REWARD_DATA
{
	// Local_130.f_4 is the transaction status in am_mp_vehicle_reward, so the
	// first four locals are padding. The previous layout had three and passed
	// the script pointers one local early, which is why the reward call wrote
	// its result beside the fields this side read.
	uint64_t PAD_0000[4];
	SCR_INT TransactionStatus; // f_4
	SCR_INT Garage;            // f_5
	SCR_INT GarageOffset;      // f_6
	SCR_INT ControlStatus;     // f_7
	uint64_t PAD_0008[39];

	static VEHICLE_REWARD_DATA* Get(rage::scrThread* thread);
};
static_assert(sizeof(VEHICLE_REWARD_DATA) == 47 * 8);