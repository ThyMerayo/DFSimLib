// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Testing/ReplayGenerator.h"

namespace DFSim
{
	FReplay RecordRandomReplay(uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount)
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
