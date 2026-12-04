// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Lockstep/Simulation.h"
#include "Replay/ByteStream.h"

namespace DFSim
{
	// The state of a simulation at one tick, to start from instead of from tick zero: a player who joins late, a saved
	// game, a replay that begins in the middle. It carries the bytes the simulation wrote and the hash it had then, so
	// restoring checks that what was read is what was written, on whatever platform it is read.
	//
	// The byte format is explicit and versioned, like FReplay's, and reading rejects anything inconsistent.
	struct DFSIMCORE_API FSnapshot
	{
		// "DFSN" read as little-endian bytes
		static constexpr uint32 Magic = 0x4e534644;
		static constexpr uint32 FormatVersion = 3;

		// A snapshot lists at most this many packs, and a reader refuses more
		static constexpr uint32 MaxContentPacks = 255;

		// A reader refuses a state announced bigger than this before allocating anything
		static constexpr uint32 MaxStateSize = 64 * 1024 * 1024;

		// The header bytes: magic, format version, simulation version, tick, hash, pack count, state size, and the world id after the hash. The pack ids come after the count and are not in it.
		static constexpr int32 HeaderSize = 4 + 4 + 4 + 4 + 8 + 8 + 4 + 4;

		// Identifies the simulation rules the state belongs to; a state is only meaningful to the same version
		uint32 SimVersion = 0;

		// The ticks the simulation had run
		uint32 Tick = 0;

		// The simulation's Hash() at that moment
		uint64 Hash = 0;

		// The pack ids of the mods the simulation's content comes from (ISimulation::GetContentPacks), so that the content can be found before the state is loaded.
		// Restore refuses a simulation made from other packs.
		TArray<uint64> ContentPacks;

		// The simulation's GetWorldId(), so that the world can be found before the state is loaded. Restore refuses a simulation in another world.
		uint64 WorldId = 0;

		// What ISimulation::Save wrote
		TArray<uint8> State;

		[[nodiscard]] static FSnapshot Capture(const ISimulation& Sim, uint32 InSimVersion);

		// Loads the state into Sim, which should be a fresh simulation of the same version, and checks that it is the
		// state that was captured: the same tick and the same hash. Returns false when the version differs, the
		// bytes do not load, or the result is not what was captured; Sim is then in an unknown state and must be
		// discarded.
		[[nodiscard]] bool Restore(ISimulation& Sim, uint32 ExpectedSimVersion) const;

		void Write(FByteWriter& Out) const;

		// Returns false, leaving Out untouched, when the bytes are truncated, have trailing data or contradict themselves
		[[nodiscard]] static bool Read(FByteReader& In, FSnapshot& Out);
	};
} // namespace DFSim
