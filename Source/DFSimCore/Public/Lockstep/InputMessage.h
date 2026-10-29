// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	// What a player sends for one tick: the commands it issued, possibly none (an empty message still counts, it says
	// the player did nothing). Its commands carry the player and tick of the message, so they are ready for
	// FLockstepQueue::Submit; neither is repeated on the wire for every command.
	//
	// The transport must make sure Player is the player the message really came from: the queue believes it.
	struct FInputMessage
	{
		// A message carries at most this many commands, which bounds what a receiver will allocate
		static constexpr int32 MaxCommands = 256;

		// Player, tick and command count, then each command's type and four arguments
		static constexpr int32 HeaderSize = 2 + 4 + 2;
		static constexpr int32 CommandSize = 2 + 4 * 4;

		uint16 Player = 0;
		uint32 Tick = 0;
		TArray<FCommand> Commands;

		// Writes nothing and returns false when there are more than MaxCommands commands
		[[nodiscard]] bool Write(FByteWriter& Out) const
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

		// Returns false, leaving Out untouched, when the bytes are truncated, have trailing data or announce more
		// commands than a message may carry; the count is checked against the bytes left before anything is allocated
		[[nodiscard]] static bool Read(FByteReader& In, FInputMessage& Out)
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
	};
} // namespace DFSim
