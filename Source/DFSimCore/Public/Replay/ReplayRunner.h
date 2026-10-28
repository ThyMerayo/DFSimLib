// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/Command.h"
#include "Replay/Replay.h"

namespace DFSim
{
	// Feeds a replay to a simulation tick by tick and collects its checksums. The simulation type provides
	//   void Step(const FCommand* Commands, int32 Count)   the commands of one tick, possibly none
	//   uint64 Hash() const                                the state checksum
	// Returns false when the replay has commands that no tick consumed (out of order or past the last tick).
	template <typename TSim> [[nodiscard]] bool RunReplay(const FReplay& Replay, TSim& Sim, TArray<uint64>& OutChecksums)
	{
		int32 Next = 0;
		for (uint32 Tick = 0; Tick < Replay.TickCount; ++Tick)
		{
			const int32 Begin = Next;
			while (Next < Replay.Commands.Num() && Replay.Commands[Next].Tick == Tick)
			{
				++Next;
			}
			Sim.Step(Replay.Commands.GetData() + Begin, Next - Begin);

			if ((Tick + 1) % Replay.ChecksumInterval == 0)
			{
				OutChecksums.Add(Sim.Hash());
			}
		}
		return Next == Replay.Commands.Num();
	}

	// Index of the first checksum that differs, or -1 when both lists are identical (including their length)
	[[nodiscard]] inline int32 FindFirstMismatch(const TArray<uint64>& A, const TArray<uint64>& B)
	{
		const int32 Common = A.Num() < B.Num() ? A.Num() : B.Num();
		for (int32 Index = 0; Index < Common; ++Index)
		{
			if (A[Index] != B[Index])
			{
				return Index;
			}
		}
		return A.Num() == B.Num() ? -1 : Common;
	}
} // namespace DFSim
