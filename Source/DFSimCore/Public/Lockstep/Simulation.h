// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/Command.h"

namespace DFSim
{
	// What the lockstep client drives: a simulation that advances one tick at a time from the commands of that tick
	// and nothing else, and can say how it looks as a single hash. It must be built from the same seed on every peer
	// and follow the determinism rules of this module.
	class ISimulation
	{
	public:
		virtual ~ISimulation() = default;

		// Runs one tick with the commands the peers agreed on, in execution order
		virtual void Step(const FCommand* Commands, int32 Count) = 0;

		// A hash of the whole state after the ticks run so far
		[[nodiscard]] virtual uint64 Hash() const = 0;
	};
} // namespace DFSim
