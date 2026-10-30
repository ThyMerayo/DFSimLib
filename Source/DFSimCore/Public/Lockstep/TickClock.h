// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// Turns elapsed real time into whole simulation ticks, with integers only: the time is counted in microseconds and
	// scaled by the tick rate, so 60 ticks per second is exactly 60 ticks per second and no fraction of a tick is ever
	// lost to rounding. Real time decides when a tick runs, never what it computes, so peers need not agree on it.
	//
	// Ticks due but not run yet are pending; the caller takes one per tick it runs. At most MaxPending are kept, so
	// after a hitch, or a wait for a slow peer, the game catches up a bounded number of ticks and drops the rest of
	// the time instead of spending several frames in a burst (the "spiral of death").
	class FTickClock
	{
	public:
		static constexpr uint64 MicrosPerSecond = 1'000'000;

		FTickClock(uint32 InTickRate, uint32 InMaxPending) : TickRate(InTickRate > 0 ? InTickRate : 1), MaxPending(InMaxPending > 0 ? InMaxPending : 1) {}

		// A single call counts at most one second, which keeps the arithmetic far from overflowing
		void Advance(uint64 ElapsedMicros)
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

		// Consumes one pending tick; false when none is due
		[[nodiscard]] bool Take()
		{
			if (Pending == 0)
			{
				return false;
			}
			--Pending;
			return true;
		}

		[[nodiscard]] uint32 GetPending() const { return Pending; }

		// How many ticks of time were discarded for exceeding MaxPending
		[[nodiscard]] uint64 GetDropped() const { return Dropped; }

		[[nodiscard]] uint32 GetTickRate() const { return TickRate; }

	private:
		uint32 TickRate;
		uint32 MaxPending;
		uint32 Pending = 0;
		uint64 Credit = 0;
		uint64 Dropped = 0;
	};
} // namespace DFSim
