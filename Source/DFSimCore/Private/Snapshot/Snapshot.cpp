// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Snapshot/Snapshot.h"

namespace DFSim
{
	FSnapshot FSnapshot::Capture(const ISimulation& Sim, uint32 InSimVersion)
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

	bool FSnapshot::Restore(ISimulation& Sim, uint32 ExpectedSimVersion) const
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

	void FSnapshot::Write(FByteWriter& Out) const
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

	bool FSnapshot::Read(FByteReader& In, FSnapshot& Out)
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
} // namespace DFSim
