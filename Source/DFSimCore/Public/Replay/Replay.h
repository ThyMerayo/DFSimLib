// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	// A recorded game: the seed, the commands of every tick and the checksum of the simulation state every
	// ChecksumInterval ticks. Replaying the commands must reproduce the checksums on every platform and compiler.
	// The byte format is explicit and versioned, and reading rejects anything inconsistent instead of trusting it.
	struct FReplay
	{
		// "DFRP" read as little-endian bytes
		static constexpr uint32 Magic = 0x50524644;
		static constexpr uint32 FormatVersion = 1;

		// Identifies the simulation rules the replay was recorded with; the caller decides what is compatible
		uint32 SimVersion = 0;
		uint64 Seed = 0;
		uint32 TickCount = 0;
		uint32 ChecksumInterval = 1;

		// Sorted by Tick. The order inside a tick is the execution order.
		TArray<FCommand> Commands;

		// Checksums[N] is the state hash after (N + 1) * ChecksumInterval ticks
		TArray<uint64> Checksums;

		void Write(FByteWriter& Out) const
		{
			Out.WriteU32(Magic);
			Out.WriteU32(FormatVersion);
			Out.WriteU32(SimVersion);
			Out.WriteU64(Seed);
			Out.WriteU32(TickCount);
			Out.WriteU32(ChecksumInterval);

			Out.WriteU32(static_cast<uint32>(Commands.Num()));
			for (int32 Index = 0; Index < Commands.Num(); ++Index)
			{
				Commands[Index].Write(Out);
			}

			Out.WriteU32(static_cast<uint32>(Checksums.Num()));
			for (int32 Index = 0; Index < Checksums.Num(); ++Index)
			{
				Out.WriteU64(Checksums[Index]);
			}
		}

		// Returns false, leaving Out untouched, when the bytes are truncated, have trailing data or contradict themselves
		[[nodiscard]] static bool Read(FByteReader& In, FReplay& Out)
		{
			FReplay Result;
			if (In.ReadU32() != Magic || In.ReadU32() != FormatVersion)
			{
				return false;
			}
			Result.SimVersion = In.ReadU32();
			Result.Seed = In.ReadU64();
			Result.TickCount = In.ReadU32();
			Result.ChecksumInterval = In.ReadU32();
			if (In.bFailed || Result.ChecksumInterval == 0)
			{
				return false;
			}

			// Counts are checked against the bytes left before anything is allocated
			const uint32 CommandCount = In.ReadU32();
			if (In.bFailed || static_cast<uint64>(CommandCount) * FCommand::SerializedSize > static_cast<uint64>(In.Remaining()))
			{
				return false;
			}
			Result.Commands.Reserve(static_cast<int32>(CommandCount));
			uint32 PreviousTick = 0;
			for (uint32 Index = 0; Index < CommandCount; ++Index)
			{
				const FCommand Command = FCommand::Read(In);
				if (Command.Tick < PreviousTick || Command.Tick >= Result.TickCount)
				{
					return false;
				}
				PreviousTick = Command.Tick;
				Result.Commands.Add(Command);
			}

			const uint32 ChecksumCount = In.ReadU32();
			if (In.bFailed || ChecksumCount != Result.TickCount / Result.ChecksumInterval || static_cast<uint64>(ChecksumCount) * 8 > static_cast<uint64>(In.Remaining()))
			{
				return false;
			}
			Result.Checksums.Reserve(static_cast<int32>(ChecksumCount));
			for (uint32 Index = 0; Index < ChecksumCount; ++Index)
			{
				Result.Checksums.Add(In.ReadU64());
			}

			if (In.bFailed || In.Remaining() != 0)
			{
				return false;
			}
			Out = Result;
			return true;
		}
	};
} // namespace DFSim
