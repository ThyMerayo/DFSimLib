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
	struct FSnapshot
	{
		// "DFSN" read as little-endian bytes
		static constexpr uint32 Magic = 0x4e534644;
		static constexpr uint32 FormatVersion = 1;

		// A reader refuses a state announced bigger than this before allocating anything
		static constexpr uint32 MaxStateSize = 64 * 1024 * 1024;

		// The header bytes: magic, format version, simulation version, tick, hash, state size
		static constexpr int32 HeaderSize = 4 + 4 + 4 + 4 + 8 + 4;

		// Identifies the simulation rules the state belongs to; a state is only meaningful to the same version
		uint32 SimVersion = 0;

		// The ticks the simulation had run
		uint32 Tick = 0;

		// The simulation's Hash() at that moment
		uint64 Hash = 0;

		// What ISimulation::Save wrote
		TArray<uint8> State;

		[[nodiscard]] static FSnapshot Capture(const ISimulation& Sim, uint32 InSimVersion)
		{
			FSnapshot Result;
			Result.SimVersion = InSimVersion;
			Result.Tick = Sim.GetTick();
			Result.Hash = Sim.Hash();
			FByteWriter Writer;
			Sim.Save(Writer);
			Result.State = Writer.Bytes;
			return Result;
		}

		// Loads the state into Sim, which should be a fresh simulation of the same version, and checks that it is the
		// state that was captured: the same tick and the same hash. Returns false when the version differs, the
		// bytes do not load, or the result is not what was captured; Sim is then in an unknown state and must be
		// discarded.
		[[nodiscard]] bool Restore(ISimulation& Sim, uint32 ExpectedSimVersion) const
		{
			if (SimVersion != ExpectedSimVersion)
			{
				return false;
			}
			FByteReader Reader(State.GetData(), State.Num());
			if (!Sim.Load(Reader) || Reader.bFailed || Reader.Remaining() != 0)
			{
				return false;
			}
			return Sim.GetTick() == Tick && Sim.Hash() == Hash;
		}

		void Write(FByteWriter& Out) const
		{
			Out.WriteU32(Magic);
			Out.WriteU32(FormatVersion);
			Out.WriteU32(SimVersion);
			Out.WriteU32(Tick);
			Out.WriteU64(Hash);
			Out.WriteU32(static_cast<uint32>(State.Num()));
			for (int32 Index = 0; Index < State.Num(); ++Index)
			{
				Out.WriteU8(State[Index]);
			}
		}

		// Returns false, leaving Out untouched, when the bytes are truncated, have trailing data or contradict themselves
		[[nodiscard]] static bool Read(FByteReader& In, FSnapshot& Out)
		{
			FSnapshot Result;
			if (In.ReadU32() != Magic || In.ReadU32() != FormatVersion)
			{
				return false;
			}
			Result.SimVersion = In.ReadU32();
			Result.Tick = In.ReadU32();
			Result.Hash = In.ReadU64();

			// The size is checked against the bytes left before anything is allocated
			const uint32 Size = In.ReadU32();
			if (In.bFailed || Size > MaxStateSize || Size != static_cast<uint32>(In.Remaining()))
			{
				return false;
			}
			Result.State.Reserve(static_cast<int32>(Size));
			for (uint32 Index = 0; Index < Size; ++Index)
			{
				Result.State.Add(In.ReadU8());
			}
			if (In.bFailed)
			{
				return false;
			}
			Out = Result;
			return true;
		}
	};
} // namespace DFSim
