// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"

namespace DFSim
{
	// A player action, stamped with the tick it executes on. The simulation interprets Type and Args; the replay
	// only stores them. Commands within a tick run in the order they are stored.
	struct FCommand
	{
		static constexpr int32 SerializedSize = 4 + 2 + 2 + 4 * 4;

		uint32 Tick = 0;
		uint16 Player = 0;
		uint16 Type = 0;
		int32 Args[4] = { 0, 0, 0, 0 };

		void Write(FByteWriter& Out) const
		{
			Out.WriteU32(Tick);
			Out.WriteU16(Player);
			Out.WriteU16(Type);
			for (int32 Index = 0; Index < 4; ++Index)
			{
				Out.WriteI32(Args[Index]);
			}
		}

		[[nodiscard]] static FCommand Read(FByteReader& In)
		{
			FCommand Result;
			Result.Tick = In.ReadU32();
			Result.Player = In.ReadU16();
			Result.Type = In.ReadU16();
			for (int32 Index = 0; Index < 4; ++Index)
			{
				Result.Args[Index] = In.ReadI32();
			}
			return Result;
		}

		friend bool operator==(const FCommand&, const FCommand&) = default;
	};
} // namespace DFSim
