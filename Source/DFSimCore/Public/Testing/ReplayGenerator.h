// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Random/Pcg32.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRunner.h"
#include "Testing/ToySim.h"

namespace DFSim
{
	// Records a seeded random game on the toy simulation: zero to three commands per tick from random players,
	// with the checksums filled in by running it. The same arguments give the same replay on every platform.
	[[nodiscard]] inline FReplay RecordRandomReplay(uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount)
	{
		FReplay Replay;
		Replay.SimVersion = FToySim::Version;
		Replay.Seed = Seed;
		Replay.TickCount = TickCount;
		Replay.ChecksumInterval = ChecksumInterval;

		// A stream of its own, so the commands do not depend on how the simulation consumes its RNG
		FPcg32 Rng(Seed, 1);
		for (uint32 Tick = 0; Tick < TickCount; ++Tick)
		{
			const uint32 Count = Rng.NextBounded(4);
			for (uint32 Index = 0; Index < Count; ++Index)
			{
				FCommand Command;
				Command.Tick = Tick;
				Command.Player = static_cast<uint16>(Rng.NextBounded(PlayerCount));
				Command.Type = static_cast<uint16>(Rng.NextBounded(3));
				for (int32 Arg = 0; Arg < 4; ++Arg)
				{
					Command.Args[Arg] = static_cast<int32>(Rng.Next());
				}
				Replay.Commands.Add(Command);
			}
		}

		FToySim Sim;
		Sim.Init(Seed);
		(void)RunReplay(Replay, Sim, Replay.Checksums);
		return Replay;
	}
} // namespace DFSim
