// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Replay/Replay.h"

namespace DFSim
{
	void FReplay::Write(FByteWriter& Out) const
	{
		Out.WriteU32(Magic);
		Out.WriteU32(FormatVersion);
		Out.WriteU32(SimVersion);
		Out.WriteU64(Seed);
		Out.WriteU64(WorldId);
		Out.WriteU32(TickCount);
		Out.WriteU32(ChecksumInterval);

		Out.WriteU32(static_cast<uint32>(ContentPacks.Num()));
		for (int32 Index = 0; Index < ContentPacks.Num(); ++Index)
		{
			Out.WriteU64(ContentPacks[Index]);
		}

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

	bool FReplay::Read(FByteReader& In, FReplay& Out)
	{
		FReplay Result;
		if (In.ReadU32() != Magic || In.ReadU32() != FormatVersion)
		{
			return false;
		}
		Result.SimVersion = In.ReadU32();
		Result.Seed = In.ReadU64();
		Result.WorldId = In.ReadU64();
		Result.TickCount = In.ReadU32();
		Result.ChecksumInterval = In.ReadU32();
		if (In.bFailed || Result.ChecksumInterval == 0)
		{
			return false;
		}

		const uint32 PackCount = In.ReadU32();
		if (In.bFailed || PackCount > MaxContentPacks || static_cast<uint64>(PackCount) * 8 > static_cast<uint64>(In.Remaining()))
		{
			return false;
		}
		for (uint32 Index = 0; Index < PackCount; ++Index)
		{
			const uint64 PackId = In.ReadU64();
			if (PackId == 0 || (Index > 0 && PackId <= Result.ContentPacks[static_cast<int32>(Index) - 1]))
			{
				return false;
			}
			Result.ContentPacks.Add(PackId);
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
} // namespace DFSim
