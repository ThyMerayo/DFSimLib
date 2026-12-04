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
	[[nodiscard]] DFSIMFACTORY_API FReplay RecordFactoryReplay(uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount);
} // namespace DFSim
