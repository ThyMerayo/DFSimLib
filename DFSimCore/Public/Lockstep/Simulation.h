// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"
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

		// The number of ticks run so far
		[[nodiscard]] virtual uint32 GetTick() const = 0;

		// Writes the whole state: everything a simulation of the same version needs to go on from here exactly as this
		// one would, the random number generators included. It is what FSnapshot stores.
		virtual void Save(FByteWriter& Out) const = 0;

		// Replaces the state with one written by Save, starting at the reader's position. Returns false, leaving the
		// simulation as it was, when the bytes are truncated or make no sense; it never trusts what it reads.
		[[nodiscard]] virtual bool Load(FByteReader& In) = 0;

		// Appends the pack ids of the mods the simulation's content comes from (the base game is not listed), in ascending order, which is what a snapshot and a
		// replay record so that a loader can find the content before it makes a simulation. A simulation with no content of its own adds none.
		virtual void GetContentPacks(TArray<uint64>& Out) const = 0;

		// The id of the world the simulation runs in when that is more than its seed: what a snapshot and a replay record so that a loader can find the world before it
		// makes a simulation. 0, the default, is a world that the seed makes.
		virtual uint64 GetWorldId() const { return 0; }
	};
} // namespace DFSim
