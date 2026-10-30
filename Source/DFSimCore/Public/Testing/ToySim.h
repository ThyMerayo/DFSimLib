// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Hash/StateHasher.h"
#include "Math/Fixed.h"
#include "Random/Pcg32.h"
#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	// Placeholder simulation that exercises the same machinery the real one will: fixed-point multiply and divide with
	// wrapping, an owned RNG, and player commands, hashed field by field. It exists so the replay and checksum
	// pipeline can be tested before the factory simulation does; change its rules and every golden checksum changes.
	struct FToySim
	{
		static constexpr uint32 Version = 1;
		static constexpr int32 CellCount = 64;

		TArray<FFixed> Cells;
		FPcg32 Rng;
		uint32 Tick = 0;

		void Init(uint64 Seed)
		{
			Rng.Seed(Seed, 54);
			Tick = 0;
			Cells.Reset();
			for (int32 Index = 0; Index < CellCount; ++Index)
			{
				Cells.Add(FFixed::FromInt(static_cast<int32>(Rng.NextBounded(100))));
			}
		}

		void Step(const FCommand* Commands, int32 Count)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Apply(Commands[Index]);
			}

			// Every cell passes a sixteenth of its content to the next one
			const FFixed Rate = FFixed::FromRatio(1, 16);
			for (int32 Index = 0; Index < CellCount; ++Index)
			{
				const FFixed Flow = Cells[Index] * Rate;
				Cells[Index] -= Flow;
				Cells[(Index + 1) % CellCount] += Flow;
			}

			if (Rng.NextBounded(8) == 0)
			{
				const int32 Target = static_cast<int32>(Rng.NextBounded(static_cast<uint32>(CellCount)));
				Cells[Target] += FFixed::FromInt(1) / FFixed::FromInt(3);
			}
			++Tick;
		}

		void Save(FByteWriter& Out) const
		{
			Out.WriteU32(Tick);
			Out.WriteU64(Rng.State);
			Out.WriteU64(Rng.Inc);
			Out.WriteU32(static_cast<uint32>(Cells.Num()));
			for (int32 Index = 0; Index < Cells.Num(); ++Index)
			{
				Out.WriteI32(Cells[Index].Raw);
			}
		}

		// Returns false, leaving the simulation as it was, when the bytes are truncated or cannot be a saved state
		[[nodiscard]] bool Load(FByteReader& In)
		{
			const uint32 LoadedTick = In.ReadU32();
			const uint64 LoadedState = In.ReadU64();
			const uint64 LoadedInc = In.ReadU64();
			const uint32 Count = In.ReadU32();
			// The increment of a generator is always odd, and the number of cells is fixed
			if (In.bFailed || (LoadedInc & 1) == 0 || Count != static_cast<uint32>(CellCount))
			{
				return false;
			}
			TArray<FFixed> LoadedCells;
			for (int32 Index = 0; Index < CellCount; ++Index)
			{
				LoadedCells.Add(FFixed::FromRaw(In.ReadI32()));
			}
			if (In.bFailed)
			{
				return false;
			}
			Tick = LoadedTick;
			Rng.State = LoadedState;
			Rng.Inc = LoadedInc;
			Cells = LoadedCells;
			return true;
		}

		[[nodiscard]] uint64 Hash() const
		{
			FStateHasher Hasher;
			Hasher.AddU32(Tick);
			Hasher.AddU64(Rng.State);
			Hasher.AddU64(Rng.Inc);
			for (int32 Index = 0; Index < Cells.Num(); ++Index)
			{
				Hasher.AddI32(Cells[Index].Raw);
			}
			return Hasher.Finish();
		}

	private:
		[[nodiscard]] static int32 CellIndex(int32 Value) { return static_cast<int32>(static_cast<uint32>(Value) % static_cast<uint32>(CellCount)); }

		void Apply(const FCommand& Command)
		{
			switch (Command.Type)
			{
				case 0:
					// Inject: add the raw amount in Args[1] to the cell in Args[0]
					Cells[CellIndex(Command.Args[0])] += FFixed::FromRaw(Command.Args[1]);
					break;
				case 1:
				{
					// Transfer: move half of the cell in Args[0] to the cell in Args[1]
					const int32 From = CellIndex(Command.Args[0]);
					const FFixed Amount = Cells[From] / FFixed::FromInt(2);
					Cells[From] -= Amount;
					Cells[CellIndex(Command.Args[1])] += Amount;
					break;
				}
				default:
					// Unknown commands are a no-op, the same on every peer
					break;
			}
		}
	};
} // namespace DFSim
