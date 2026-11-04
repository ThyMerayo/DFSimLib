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
	[[nodiscard]] DFSIMCORE_API FReplay RecordRandomReplay(uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount);
} // namespace DFSim
