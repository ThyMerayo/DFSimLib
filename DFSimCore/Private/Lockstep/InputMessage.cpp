// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Lockstep/InputMessage.h"

namespace DFSim
{
	bool FInputMessage::Write(FByteWriter& Out) const
	{
		if (Commands.Num() > MaxCommands)
		{
			return false;
		}
		Out.WriteU16(Player);
		Out.WriteU32(Tick);
		Out.WriteU16(static_cast<uint16>(Commands.Num()));
		for (int32 Index = 0; Index < Commands.Num(); ++Index)
		{
			Out.WriteU16(Commands[Index].Type);
			for (int32 Arg = 0; Arg < 4; ++Arg)
			{
				Out.WriteI32(Commands[Index].Args[Arg]);
			}
		}
		return true;
	}

	bool FInputMessage::Read(FByteReader& In, FInputMessage& Out)
	{
		FInputMessage Result;
		Result.Player = In.ReadU16();
		Result.Tick = In.ReadU32();
		const uint32 Count = In.ReadU16();
		if (In.bFailed || Count > static_cast<uint32>(MaxCommands) || static_cast<uint64>(Count) * CommandSize != static_cast<uint64>(In.Remaining()))
		{
			return false;
		}
		Result.Commands.Reserve(static_cast<int32>(Count));
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			FCommand Command;
			Command.Player = Result.Player;
			Command.Tick = Result.Tick;
			Command.Type = In.ReadU16();
			for (int32 Arg = 0; Arg < 4; ++Arg)
			{
				Command.Args[Arg] = In.ReadI32();
			}
			Result.Commands.Add(Command);
		}
		if (In.bFailed)
		{
			return false;
		}
		Out = Result;
		return true;
	}
} // namespace DFSim
