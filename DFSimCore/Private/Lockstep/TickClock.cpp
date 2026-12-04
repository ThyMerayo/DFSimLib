// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Lockstep/TickClock.h"

namespace DFSim
{
	void FTickClock::Advance(uint64 ElapsedMicros)
	{
		if (ElapsedMicros > MicrosPerSecond)
		{
			ElapsedMicros = MicrosPerSecond;
		}
		// In units of microseconds * ticks per second: a tick is due every MicrosPerSecond of them
		Credit += ElapsedMicros * TickRate;
		const uint64 Whole = Credit / MicrosPerSecond;
		Credit %= MicrosPerSecond;

		const uint64 Room = MaxPending - Pending;
		if (Whole > Room)
		{
			Dropped += Whole - Room;
			Pending = MaxPending;
		}
		else
		{
			Pending += static_cast<uint32>(Whole);
		}
	}

	bool FTickClock::Take()
	{
		if (Pending == 0)
		{
			return false;
		}
		--Pending;
		return true;
	}
} // namespace DFSim
