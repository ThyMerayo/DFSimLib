// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Factory/FactorySimulation.h"
#include "Random/Pcg32.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRunner.h"

namespace DFSim
{
	// Records a seeded random game on the factory: up to three build and remove commands per tick from random
	// players, aimed a little beyond the edges and with the odd unknown building, direction and command, so that the
	// refusals are part of the game. The checksums are filled in by running it; the same arguments give the same replay
	// on every platform.
	[[nodiscard]] inline FReplay RecordFactoryReplay(uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount)
	{
		FReplay Replay;
		Replay.SimVersion = FFactorySimulation::Version;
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
				// Mostly Place, a third Remove, rarely something unknown
				const uint32 Kind = Rng.NextBounded(20);
				Command.Type = Kind == 0 ? static_cast<uint16>(9) : static_cast<uint16>(Kind < 7 ? EFactoryCommand::Remove : EFactoryCommand::Place);
				Command.Args[0] = static_cast<int32>(Rng.NextBounded(FFactorySimulation::Width + 4)) - 2;
				Command.Args[1] = static_cast<int32>(Rng.NextBounded(FFactorySimulation::Height + 4)) - 2;
				Command.Args[2] = static_cast<int32>(Rng.NextBounded(static_cast<uint32>(EBuilding::Count) + 1));
				Command.Args[3] = static_cast<int32>(Rng.NextBounded(static_cast<uint32>(EDirection::Count) + 1));
				Replay.Commands.Add(Command);
			}
		}

		FFactorySimulation Sim(Seed);
		(void)RunReplay(Replay, Sim, Replay.Checksums);
		return Replay;
	}
} // namespace DFSim
